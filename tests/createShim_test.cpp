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

#include "test_config.h"
#include "kshimdata.h"

#include "nlohmann/json.hpp"

#include <map>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace {

// dump_args create a json file that we parse
auto readArgs()
{
    nlohmann::json json;
    std::ifstream in;
    in.open("dump_args.json");
    in >> json;
    in.close();

    return json["args"].get<std::vector<std::string>>();
}

#ifndef __APPLE__
uint16_t readMachine(const std::filesystem::path &binary)
{
    std::ifstream in(binary, std::ios::binary);
    auto read16 = [&in](std::streamoff offset) {
        unsigned char data[2] = {};
        in.seekg(offset);
        in.read(reinterpret_cast<char *>(data), sizeof(data));
        return static_cast<uint16_t>(data[0] | data[1] << 8);
    };
#ifdef _WIN32
    return read16(read16(0x3c) + 4);
#else
    return read16(18);
#endif
}

uint16_t expectedMachine(const std::string &arch)
{
#ifdef _WIN32
    static const std::map<std::string, uint16_t> machines = {
        { "x86_64", 0x8664 }, { "x86_32", 0x14c }, { "arm64", 0xaa64 }, { "arm32", 0x1c4 }
    };
#else
    static const std::map<std::string, uint16_t> machines = {
        { "x86_64", 62 }, { "x86_32", 3 }, { "arm64", 183 }, { "arm32", 40 }
    };
#endif
    return machines.at(arch);
}
#endif
}
int main()
{
    KLog::setLoggingEnabled(true);
    KLog::setStdLoggingEnabled(true);

    const auto kshimgen =
            (KShimTest::binaryDir() / "kshimgen"_ks).replace_extension(KShimLib::exeSuffix);

    const auto dump_args =
            (KShimTest::binaryDir() / "dump_args"_ks).replace_extension(KShimLib::exeSuffix);


    {
        // test whether the args are correctly passed
        kLog << "Test: args";
        const auto test =
                (std::filesystem::current_path() / "test"_ks).replace_extension(KShimLib::exeSuffix);


        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"_ks, "test"_ks, dump_args.native() }),
                0);

        TEST_EQ(KShimLib::run(test, { "-h"_ks }), 0);

        auto args = readArgs();
        TEST_EQ(std::filesystem::path(args[0]).filename(), dump_args.filename());
        TEST_EQ(args[1], "-h");
    }

    {
        // test that arg0 is the name of the test
        kLog << "Test: --keep-arg0";
        const auto test =
                (std::filesystem::current_path() / "test2"_ks).replace_extension(KShimLib::exeSuffix);

        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"_ks, "test2"_ks, dump_args.native(),
                                "--keep-argv0"_ks }),
                0);
        TEST_EQ(KShimLib::run(test, { "-h"_ks }), 0);

        auto args = readArgs();
        TEST_EQ(std::filesystem::path(args[0]), test);
        TEST_EQ(args[1], "-h");
    }

#ifndef __APPLE__
    {
        kLog << "Test: --arch";
        std::stringstream archs(KSHIM_NATIVE_ARCHITECTURE "," KSHIM_EMBEDDED_ARCHITECTURES);
        std::string arch;
        while (std::getline(archs, arch, ',')) {
            const KShimLib::string archArg(arch.cbegin(), arch.cend());
            const auto name = KShimLib::string("test_"_ks) + archArg;
            const auto shim = (std::filesystem::current_path() / name)
                                      .replace_extension(KShimLib::exeSuffix);
            TEST_EQ(KShimLib::run(KShimData(kshimgen),
                                  { "--create"_ks, name, dump_args.native(),
                                    "--arch"_ks, archArg }),
                    0);
            TEST_EQ(readMachine(shim), expectedMachine(arch));
        }

        const std::string nativeName = KSHIM_NATIVE_ARCHITECTURE;
        const KShimLib::string nativeArch(nativeName.cbegin(), nativeName.cend());
        const auto native = (std::filesystem::current_path()
                             / (KShimLib::string("test_"_ks) + nativeArch))
                                    .replace_extension(KShimLib::exeSuffix);
        TEST_EQ(KShimLib::run(native, { "-h"_ks }), 0);
        TEST_EQ(readArgs()[1], "-h");

        const auto unsupported = (std::filesystem::current_path() / "test_unsupported"_ks)
                                         .replace_extension(KShimLib::exeSuffix);
        const bool created = KShimLib::run(KShimData(kshimgen),
                                           { "--create"_ks, "test_unsupported"_ks,
                                             dump_args.native(), "--arch"_ks,
                                             "pdp11"_ks })
                == 0;
        TEST_EQ(created, false);
        TEST_EQ(KShimLib::exists(unsupported), false);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: arguments that are not valid UTF-8";
        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"s, "test_encoding"s, "/bin/sh"s, "--"s, "-c"s,
                                "[ \"$1\" = \"$(printf 'caf\\351')\" ]"s, "sh"s, "caf\xe9"s }),
                0);
        const auto shim = std::filesystem::current_path() / "test_encoding";
        TEST_EQ(KShimLib::run(shim, {}), 0);
        setenv("KSHIM_LOG", "1", true);
        setenv("KSHIM_LOG_STD", "1", true);
        const int resultWithLog = KShimLib::run(shim, {});
        unsetenv("KSHIM_LOG");
        unsetenv("KSHIM_LOG_STD");
        TEST_EQ(resultWithLog, 0);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: signals";
        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"_ks, "test_signal"_ks, "/bin/sh"s }),
                0);
        TEST_EQ(KShimLib::run(KShimData("/bin/sh"),
                              { "-c"s, "./test_signal -c 'kill -TERM $$'; exit $?"s }),
                143);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: --enable-env-override works when the default target is missing";
        const auto shim = std::filesystem::current_path() / "test_override";
        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"s, shim.native(), "kshim_missing_target"s,
                                "--enable-env-override"s }),
                0);
        const bool startedWithoutOverride = KShimLib::run(shim, {}) == 0;
        TEST_EQ(startedWithoutOverride, false);
        setenv("KSHIM_test_override", dump_args.c_str(), true);
        const int result = KShimLib::run(shim, { "-h"s });
        unsetenv("KSHIM_test_override");
        TEST_EQ(result, 0);
        TEST_EQ(readArgs()[1], "-h");
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: a shim must not find itself through a symlink";
        const auto dir = std::filesystem::current_path() / "test_self";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "real");
        std::filesystem::create_directory_symlink("real", dir / "link");
        const auto shim = dir / "real/test_loop";
        TEST_EQ(KShimLib::run(KShimData(kshimgen), { "--create"s, shim.native(), "test_loop"s }),
                0);
        KShimData data(shim);
        data.addEnvVar({ "PATH", (dir / "link").native() });
        const auto path = KShimLib::getenv("PATH");
        const bool started = KShimLib::run(data, {}) == 0;
        setenv("PATH", path.data(), true);
        TEST_EQ(started, false);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: shims must not start each other in a loop";
        const auto dir = std::filesystem::current_path() / "test_shim_loop";
        std::filesystem::remove_all(dir);
        for (const auto &name : { "a", "b", "c" }) {
            std::filesystem::create_directories(dir / name);
        }
        for (const auto &name : { "a", "b" }) {
            TEST_EQ(KShimLib::run(KShimData(kshimgen),
                                  { "--create"s, (dir / name / "loop_tool").native(),
                                    "loop_tool"s }),
                    0);
        }
        const auto path = KShimLib::getenv("PATH");
        KShimData data(dir / "a/loop_tool");
        data.addEnvVar({ "PATH", (dir / "a").native() + ":" + (dir / "b").native() + ":"
                                     + (dir / "c").native() + ":" + path });
        const bool startedWithoutTarget = KShimLib::run(data, {}) == 0;

        std::ofstream(dir / "c/loop_tool") << "#!/bin/sh\n"
                                              "[ -n \"$KSHIM_TEST_RESTARTED\" ] && exit 42\n"
                                              "export KSHIM_TEST_RESTARTED=1\n"
                                              "exec loop_tool\n";
        std::filesystem::permissions(dir / "c/loop_tool", std::filesystem::perms::owner_all);
        const int result = KShimLib::run(data, {});
        setenv("PATH", path.data(), true);
        TEST_EQ(startedWithoutTarget, false);
        TEST_EQ(result, 42);

        const auto self = dir / "self";
        const int createdSelf = KShimLib::run(KShimData(kshimgen),
                                              { "--create"s, self.native(), self.native() });
        TEST_EQ(createdSelf, 0);
        const bool startedSelf = KShimLib::run(self, {}) == 0;
        TEST_EQ(startedSelf, false);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: directories in PATH are not executables";
        const auto dir = std::filesystem::current_path() / "test_directory";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "first/dump_args");
        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"s, (dir / "shim").native(), "dump_args"s }),
                0);
        const auto path = KShimLib::getenv("PATH");
        KShimData data(dir / "shim");
        data.addEnvVar(
                { "PATH", (dir / "first").native() + ":" + KShimTest::binaryDir().native() });
        const int result = KShimLib::run(data, {});
        setenv("PATH", path.data(), true);
        TEST_EQ(result, 0);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: shims respect the umask";
        const auto shim = std::filesystem::current_path() / "test_umask";
        for (const auto &[mask, expected] : { std::pair<mode_t, mode_t> { 077, 0700 }, { 022, 0755 } }) {
            std::filesystem::remove(shim);
            const auto oldMask = umask(mask);
            const int created = KShimLib::run(KShimData(kshimgen),
                                              { "--create"s, shim.native(), dump_args.native() });
            umask(oldMask);
            TEST_EQ(created, 0);
            struct stat sb = {};
            TEST_EQ(stat(shim.c_str(), &sb), 0);
            const mode_t mode = sb.st_mode & 0777;
            TEST_EQ(mode, expected);
        }
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: only executable files next to the shim are used as target";
        const auto dir = std::filesystem::current_path() / "test_adjacent";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "directory/dump_args");
        std::filesystem::create_directories(dir / "file");
        std::ofstream(dir / "file/dump_args") << "not executable";
        const auto path = KShimLib::getenv("PATH");
        for (const auto &name : { "directory", "file" }) {
            const auto shim = dir / name / "shim";
            const int created = KShimLib::run(KShimData(kshimgen),
                                              { "--create"s, shim.native(), "dump_args"s });
            TEST_EQ(created, 0);
            KShimData data(shim);
            data.addEnvVar({ "PATH", KShimTest::binaryDir().native() });
            const int result = KShimLib::run(data, {});
            setenv("PATH", path.data(), true);
            TEST_EQ(result, 0);
        }
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: a target can restart itself through the shim";
        const auto dir = std::filesystem::current_path() / "test_restart";
        std::filesystem::remove_all(dir);
        for (const auto &name : { "shims", "first", "second" }) {
            std::filesystem::create_directories(dir / name);
        }
        const auto shim = dir / "shims/restart_tool";
        const int created = KShimLib::run(KShimData(kshimgen),
                                          { "--create"s, shim.native(), "restart_tool"s });
        TEST_EQ(created, 0);
        std::ofstream(dir / "first/restart_tool")
                << "#!/bin/sh\n"
                   "[ \"${1:-0}\" -ge 150 ] && exit 42\n"
                   "exec restart_tool $((${1:-0} + 1))\n";
        std::ofstream(dir / "second/restart_tool") << "#!/bin/sh\nexit 1\n";
        for (const auto &name : { "first", "second" }) {
            std::filesystem::permissions(dir / name / "restart_tool",
                                         std::filesystem::perms::owner_all);
        }
        const auto path = KShimLib::getenv("PATH");
        KShimData data(shim);
        data.addEnvVar({ "PATH", (dir / "shims").native() + ":" + (dir / "first").native() + ":"
                                     + (dir / "second").native() + ":" + path });
        const int result = KShimLib::run(data, {});
        setenv("PATH", path.data(), true);
        TEST_EQ(result, 42);
    }
#endif

#ifndef _WIN32
    {
        kLog << "Test: creating a shim must not overwrite its target";
        const auto dir = std::filesystem::current_path() / "test_overwrite";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        const auto real = dir / "real";
        const auto link = dir / "link";
        std::filesystem::copy_file(dump_args, real);
        const auto size = std::filesystem::file_size(real);

        std::filesystem::create_symlink("real", link);
        TEST_EQ(KShimLib::run(KShimData(kshimgen), { "--create"s, link.native(), real.native() }),
                0);
        TEST_EQ(std::filesystem::is_symlink(link), false);
        TEST_EQ(std::filesystem::file_size(real), size);
        TEST_EQ(KShimLib::run(link, {}), 0);

        std::filesystem::remove(link);
        std::filesystem::create_hard_link(real, link);
        for (const auto &output : { real, link }) {
            const bool created = KShimLib::run(KShimData(kshimgen),
                                               { "--create"s, output.native(), real.native() })
                    == 0;
            TEST_EQ(created, false);
            TEST_EQ(std::filesystem::file_size(real), size);
        }

        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"s, (dir / "dump_args").native(), "dump_args"s }),
                0);
        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"s, (dir / "dump_args").native(), "dump_args"s }),
                0);
    }
#endif

    {
        kLog << "Test: invalid arguments";
        const auto shim = (std::filesystem::current_path() / "test_invalid"_ks)
                                  .replace_extension(KShimLib::exeSuffix);
        const std::vector<std::vector<KShimLib::string_view>> invalidArgs = {
            { "--unknown"_ks },
#ifndef __APPLE__
            { "--arch"_ks, ""_ks },
#endif
            { "--env"_ks, "KEY"_ks },
            { "--env"_ks, "=value"_ks },
            { "--enable-env-override"_ks, "--env"_ks, "KEY=value"_ks },
            { "--enable-env-override"_ks, "--"_ks, "arg"_ks },
        };
        for (const auto &invalid : invalidArgs) {
            std::vector<KShimLib::string_view> args = { "--create"_ks,
                                                        "test_invalid"_ks,
                                                        dump_args.native() };
            args.insert(args.end(), invalid.cbegin(), invalid.cend());
            TEST_EQ(KShimLib::run(KShimData(kshimgen), args), 1);
            TEST_EQ(KShimLib::exists(shim), false);
        }
    }

#ifndef _WIN32
    {
        kLog << "Test: payload";
        const auto shim = std::filesystem::current_path() / "test_payload";
        const std::string arg(KShimLib::DataStorageSize / 2, 'x');
        TEST_EQ(KShimLib::run(KShimData(kshimgen),
                              { "--create"s, shim.native(), dump_args.native(), "--"s, arg }),
                0);
        TEST_EQ(KShimLib::run(shim, {}), 0);
        TEST_EQ((readArgs()[1] == arg), true);

        TEST_EQ(KShimLib::run(KShimData(KSHIM_STRIP), { shim.native() }), 0);
#ifdef __APPLE__
        TEST_EQ(KShimLib::run(KShimData("/usr/bin/codesign"), { "-f"s, "-s"s, "-"s, shim.native() }),
                0);
#endif
        TEST_EQ(KShimLib::run(shim, {}), 0);
        TEST_EQ((readArgs()[1] == arg), true);

        const auto tooBig = std::filesystem::current_path() / "test_payload_too_big";
        const std::string tooBigArg(KShimLib::DataStorageSize, 'x');
        const bool created =
                KShimLib::run(KShimData(kshimgen),
                              { "--create"s, tooBig.native(), dump_args.native(), "--"s, tooBigArg })
                == 0;
        TEST_EQ(created, false);
        TEST_EQ(KShimLib::exists(tooBig), false);
    }
#endif

#ifdef __linux__
    {
        kLog << "Test: write errors";
        const bool created = KShimLib::run(KShimData(kshimgen),
                                           { "--create"s, "/dev/full"s, dump_args.native() })
                == 0;
        TEST_EQ(created, false);
    }
#endif

#ifdef _WIN32
    {
        kLog << "Test: names with dots and targets without .exe";
        const auto dir = std::filesystem::current_path() / L"test_extension";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / L"path/directory3.11");
        std::filesystem::create_directories(dir / L"path2");
        std::filesystem::copy_file(dump_args, dir / L"path/kshim_tool3.11.exe");
        std::filesystem::copy_file(dump_args, dir / L"path/kshim_tool.exe");
        std::filesystem::copy_file(dump_args, dir / L"path2/directory3.11.exe");
        std::filesystem::copy_file(dump_args, dir / L"side.exe");
        std::filesystem::copy_file(dump_args, dir / L"side3.11.exe");

        const auto path = KShimLib::getenv(L"PATH");
        SetEnvironmentVariableW(
                L"PATH",
                ((dir / L"path").native() + L";" + (dir / L"path2").native() + L";" + path).data());
        const std::vector<std::vector<std::wstring>> shims = {
            { L"shim3.10", L"shim3.10.exe", dump_args.native() },
            { L"shim3.11", L"shim3.11.exe", dump_args.native() },
            { L"shim", L"shim.exe", L"kshim_tool3.11" },
            { L"shim_exe.EXE", L"shim_exe.exe", L"kshim_tool3.11.exe" },
            { L"shim_cmd.cmd", L"shim_cmd.exe", L"kshim_tool" },
            { L"shim_directory", L"shim_directory.exe", L"directory3.11" },
            { L"shim_side", L"shim_side.exe", L"side" },
            { L"shim_side3.11", L"shim_side3.11.exe", L"side3.11" },
            { L"shim_absolute", L"shim_absolute.exe", (dir / L"path/kshim_tool3.11").native() },
        };
        for (const auto &shim : shims) {
            const int created = KShimLib::run(
                    KShimData(kshimgen), { L"--create"s, (dir / shim[0]).native(), shim[2] });
            TEST_EQ(created, 0);
            TEST_EQ(KShimLib::exists(dir / shim[1]), true);
            const int result = KShimLib::run(dir / shim[1], { L"-h"s });
            TEST_EQ(result, 0);
        }
        SetEnvironmentVariableW(L"PATH", path.data());
    }

    {
        kLog << "Test: no shim is left behind when the target is missing";
        const auto shim = std::filesystem::current_path() / L"test_missing.exe";
        std::filesystem::remove(shim);
        const bool created =
                KShimLib::run(KShimData(kshimgen),
                              { L"--create"s, shim.native(), L"kshim_missing_target.exe"s })
                == 0;
        TEST_EQ(created, false);
        TEST_EQ(KShimLib::exists(shim), false);
    }
#endif

    kLog << "End";
}
