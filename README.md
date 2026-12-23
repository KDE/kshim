# Simple application wrapper

```
> kshimgen
KShimgen 0.6.0:
--create shim target                    Create a shim
--env key=val                           additional environment variables for the shim
--enable-env-override                   whether to allow overriding the target with the env var KSHIM_shim
--keep-argv0                            whether to keep the original arg0 (emulates symlinks)
--arch arch                             the architecture of the shim, available: x86_64 (only supported on Linux and Windows)
--gui                                   create a gui application (only supported on Windows)
-- arg1 arg2 arg3...                    arguments that get passed to the target
```

## Shims for multiple architectures
By default `kshimgen` can only create shims for the architecture it was built for.
On Linux and Windows, shims for additional architectures can be embedded:

```
> cmake -DKSHIM_EXTRA_ARCHITECTURES=arm64 ...
> kshimgen --create shim target --arch arm64
```

`KSHIM_EXTRA_ARCHITECTURES` is a list of `x86_64`, `x86_32`, `arm64` and `arm32`. The build fails if one of them can't be built.

With `auto` all architectures the installed compilers can build are added, others are skipped. The result depends on the machine, so list the architectures you rely on, e.g. `arm64;auto`.

- MSVC: the matching compiler and libraries of the same Visual Studio installation are used.
- GCC and Clang: `<triple>-g++` or `<triple>-clang++` is used, e.g. `aarch64-linux-gnu-g++`. If neither exists, Clang falls back to its own cross compilation support.
- To use a different toolchain set `KSHIM_CMAKE_ARGS_<arch>`, e.g. `-DKSHIM_CMAKE_ARGS_arm64=-DCMAKE_CXX_COMPILER:FILEPATH=/opt/arm64/bin/g++`.

## Architecture
The project consists out of two main components:

### `kshim`
 A simple binary containing a MessagePack encoded description of the target application to run, the arguments and environment variables that are passed to it, and some options.

### `kshimgen`
`kshimgen` has an embedded copy of `kshim`.
 When invoked with `--create`, the embedded version of `kshim` is written to the target location and the options are stored in it.
 On Windows they are stored as a resource, on other platforms in a dedicated section that is reserved at build time, up to 16 KiB.

