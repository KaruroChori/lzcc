// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (c) 2026 karurochari
// Copyright (c) 2026 lazy-eggplant
//
// Public C ABI for compiling in-process with the lzcc/ftlc compiler core.

#ifndef LZCC_COMPILE_H
#define LZCC_COMPILE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LZCC_COMPILE_ABI_VERSION 1u

// Receives a chunk of text. `data` is only valid for the duration of the call.
typedef void (*lzcc_write_fn)(const char* data, size_t size, void* user);

typedef struct lzcc_compile_callbacks {
    // Diagnostics normally written to stderr. NULL writes to stderr.
    lzcc_write_fn diagnostic;
    // Output normally written to stdout (for example -E). NULL writes to stdout.
    lzcc_write_fn output;
    void* user;
} lzcc_compile_callbacks;

// Returns LZCC_COMPILE_ABI_VERSION.
unsigned int lzcc_compile_abi_version(void);

// Compiles using the standalone compiler's command-line syntax. argv[0] is
// the program name; the personality is always the standalone compiler, not the
// lzcc driver. The output file is written to disk as usual.
//
// Returns 0 on success, 1 on compile/link errors, 2 for an invalid command
// line, and 4 for an internal compiler error. The call does not terminate the
// host process. `callbacks` may be NULL.
int lzcc_compile_args(int argc, const char* const* argv, const lzcc_compile_callbacks* callbacks);

#ifdef __cplusplus
}
#endif

#endif
