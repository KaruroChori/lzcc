// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (c) 2026 karurochari
// Copyright (c) 2026 lazy-eggplant
//
// Small C++ wrapper around the compiler library C ABI.

#pragma once

#include "compile.h"

#include <cstddef>
#include <string>
#include <vector>

namespace lzcc {

struct CompileResult {
    int status = 4;
    std::string diagnostics;
    std::string output;

    [[nodiscard]] bool ok() const noexcept { return status == 0; }
    [[nodiscard]] explicit operator bool() const noexcept { return ok(); }
};

// Compiles with command-line arguments in argv form. argv[0] is the program
// name (for example "ftlc"). Diagnostics and stdout output are captured in the
// returned result.
inline CompileResult compile(const std::vector<std::string>& argv) {
    CompileResult result;
    std::vector<const char*> ptrs;
    ptrs.reserve(argv.size());
    for (const std::string& arg : argv) ptrs.push_back(arg.c_str());

    lzcc_compile_callbacks callbacks{};
    callbacks.diagnostic = [](const char* data, std::size_t size, void* user) {
        static_cast<CompileResult*>(user)->diagnostics.append(data, size);
    };
    callbacks.output = [](const char* data, std::size_t size, void* user) {
        static_cast<CompileResult*>(user)->output.append(data, size);
    };
    callbacks.user = &result;
    result.status = lzcc_compile_args(static_cast<int>(ptrs.size()), ptrs.data(), &callbacks);
    return result;
}

}  // namespace lzcc
