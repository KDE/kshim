# SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

include(ExternalProject)

function(kshim_normalise_architecture out arch)
    string(TOLOWER "${arch}" arch)
    if (arch MATCHES "^(x86_64|amd64|x64)$")
        set(arch x86_64)
    elseif (arch MATCHES "^(x86_32|x86|i[3-6]86)$")
        set(arch x86_32)
    elseif (arch MATCHES "^(arm64|aarch64)$")
        set(arch arm64)
    elseif (arch MATCHES "^(arm|arm32|armv7.*)$")
        set(arch arm32)
    endif()
    set(${out} ${arch} PARENT_SCOPE)
endfunction()

function(kshim_native_architecture out)
    if (CMAKE_CXX_COMPILER_ARCHITECTURE_ID)
        set(arch ${CMAKE_CXX_COMPILER_ARCHITECTURE_ID})
    else()
        set(arch ${CMAKE_SYSTEM_PROCESSOR})
    endif()
    kshim_normalise_architecture(arch "${arch}")
    if (arch STREQUAL "x86_64" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(arch x86_32)
    endif()
    set(${out} ${arch} PARENT_SCOPE)
endfunction()

function(_kshim_msvc_toolchain_args out arch)
    set(msvc_x86_64 x64)
    set(msvc_x86_32 x86)
    set(msvc_arm64 arm64)
    if (NOT DEFINED msvc_${arch})
        set(${out}_ERROR "MSVC can't target ${arch}." PARENT_SCOPE)
        return()
    endif()
    set(msvc_arch ${msvc_${arch}})

    get_filename_component(host_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(host_dir "${host_dir}" DIRECTORY)
    set(compiler "${host_dir}/${msvc_arch}/cl.exe")
    if (NOT EXISTS "${compiler}")
        set(${out}_ERROR "No MSVC compiler for ${arch}: ${compiler} does not exist. \
Install the ${arch} build tools or set KSHIM_CMAKE_ARGS_${arch}." PARENT_SCOPE)
        return()
    endif()

    file(TO_CMAKE_PATH "$ENV{LIB}" lib_dirs)
    set(linker_flags "")
    foreach(dir IN LISTS lib_dirs)
        string(REGEX REPLACE "/(x64|x86|arm64)/?$" "/${msvc_arch}" arch_dir "${dir}")
        if (NOT arch_dir STREQUAL dir AND IS_DIRECTORY "${arch_dir}")
            string(APPEND linker_flags " /LIBPATH:\"${arch_dir}\"")
        endif()
    endforeach()
    string(STRIP "${linker_flags}" linker_flags)
    set(${out}
        "-DCMAKE_CXX_COMPILER:FILEPATH=${compiler}"
        "-DCMAKE_EXE_LINKER_FLAGS:STRING=${linker_flags}"
        PARENT_SCOPE)
endfunction()

function(_kshim_gnu_toolchain_args out arch)
    set(cpu_x86_64 x86_64)
    set(cpu_x86_32 i686)
    set(cpu_arm64 aarch64)
    set(cpu_arm32 arm)
    if (WIN32)
        set(abi w64-mingw32)
        set(cpu_arm32 armv7)
    elseif (arch STREQUAL "arm32")
        set(abi linux-gnueabihf)
    else()
        set(abi linux-gnu)
    endif()
    if (NOT DEFINED cpu_${arch})
        set(${out}_ERROR "Unknown architecture ${arch}, set KSHIM_CMAKE_ARGS_${arch}." PARENT_SCOPE)
        return()
    endif()
    set(triple ${cpu_${arch}}-${abi})

    set(flags "-DCMAKE_CXX_FLAGS:STRING=" "-DCMAKE_EXE_LINKER_FLAGS:STRING=")
    find_program(KSHIM_CXX_COMPILER_${arch} NAMES ${triple}-g++ ${triple}-clang++)
    if (KSHIM_CXX_COMPILER_${arch})
        set(${out} ${flags} "-DCMAKE_CXX_COMPILER:FILEPATH=${KSHIM_CXX_COMPILER_${arch}}" PARENT_SCOPE)
    elseif (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(${out}
            ${flags}
            "-DCMAKE_CXX_COMPILER:FILEPATH=${CMAKE_CXX_COMPILER}"
            "-DCMAKE_CXX_COMPILER_TARGET:STRING=${triple}"
            PARENT_SCOPE)
    else()
        set(${out}_ERROR "No compiler for ${arch} found, \
install ${triple}-g++ or set KSHIM_CMAKE_ARGS_${arch}." PARENT_SCOPE)
    endif()
endfunction()

function(_kshim_toolchain_args out arch)
    if (DEFINED KSHIM_CMAKE_ARGS_${arch})
        set(toolchain_args ${KSHIM_CMAKE_ARGS_${arch}})
    elseif (MSVC)
        _kshim_msvc_toolchain_args(toolchain_args ${arch})
    else()
        _kshim_gnu_toolchain_args(toolchain_args ${arch})
    endif()

    set(processor_x86_64 x86_64)
    set(processor_x86_32 i686)
    set(processor_arm64 aarch64)
    set(processor_arm32 arm)

    set(${out}
        "-DCMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE}"
        "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}"
        "-DCMAKE_SYSTEM_NAME:STRING=${CMAKE_SYSTEM_NAME}"
        "-DCMAKE_SYSTEM_PROCESSOR:STRING=${processor_${arch}}"
        ${toolchain_args}
        PARENT_SCOPE)
    set(${out}_ERROR "${toolchain_args_ERROR}" PARENT_SCOPE)
endfunction()

function(_kshim_can_link out arch)
    set(args ${ARGN})
    if ("${KSHIM_LINKABLE_${arch}}" STREQUAL "${args}")
        set(${out} ON PARENT_SCOPE)
        return()
    endif()
    set(${out} OFF PARENT_SCOPE)
    set(binary_dir ${PROJECT_BINARY_DIR}/shims/${arch}-test)
    file(REMOVE_RECURSE ${binary_dir})
    execute_process(
        COMMAND ${CMAKE_COMMAND} -S ${PROJECT_SOURCE_DIR}/cmake/test_architecture -B ${binary_dir}
            -G ${CMAKE_GENERATOR} ${args}
        RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if (result EQUAL 0)
        execute_process(COMMAND ${CMAKE_COMMAND} --build ${binary_dir}
            RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    endif()
    if (result EQUAL 0)
        set(KSHIM_LINKABLE_${arch} "${args}" CACHE INTERNAL "")
        set(${out} ON PARENT_SCOPE)
    endif()
endfunction()

function(kshim_detect_architectures out)
    set(found)
    if (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
        foreach(arch IN ITEMS x86_64 x86_32 arm64 arm32)
            if (arch STREQUAL KSHIM_NATIVE_ARCHITECTURE OR arch IN_LIST ARGN)
                continue()
            endif()
            _kshim_toolchain_args(args ${arch})
            if (args_ERROR)
                message(STATUS "Skipping ${arch} shims: ${args_ERROR}")
                continue()
            endif()
            _kshim_can_link(can_link ${arch} ${args})
            if (can_link)
                list(APPEND found ${arch})
            else()
                message(STATUS "Skipping ${arch} shims: the compiler can't link a test program, \
see ${PROJECT_BINARY_DIR}/shims/${arch}-test")
            endif()
        endforeach()
    endif()
    set(${out} ${found} PARENT_SCOPE)
endfunction()

function(kshim_add_architecture arch)
    _kshim_toolchain_args(args ${arch})
    if (args_ERROR)
        message(FATAL_ERROR "${args_ERROR}")
    endif()
    string(REPLACE "\"" "\\\"" args "${args}")

    set(shims kshim)
    if (WIN32)
        list(APPEND shims kshimgui)
    endif()
    set(binary_dir ${PROJECT_BINARY_DIR}/shims/${arch})
    list(TRANSFORM shims REPLACE "(.+)" "${binary_dir}/bin/\\1${CMAKE_EXECUTABLE_SUFFIX}")

    ExternalProject_Add(kshim_${arch}
        PREFIX ${PROJECT_BINARY_DIR}/shims/${arch}-prefix
        SOURCE_DIR ${PROJECT_SOURCE_DIR}
        BINARY_DIR ${binary_dir}
        CMAKE_CACHE_ARGS
            ${args}
            -DKSHIM_DISABLE_SHIMGEN:BOOL=ON
            -DBUILD_TESTING:BOOL=OFF
        BUILD_ALWAYS ON
        BUILD_BYPRODUCTS ${shims}
        INSTALL_COMMAND ""
    )
    cmrc_add_resources(kshim_embedded_resource ${shims} WHENCE ${PROJECT_BINARY_DIR})
    add_dependencies(kshim_embedded_resource kshim_${arch})
endfunction()
