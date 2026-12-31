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

#define LZCC_COMPILE_ABI_VERSION 4u

// Receives a chunk of text or output bytes. `data` is only valid for the
// duration of the call.
typedef void (*lzcc_write_fn)(const char* data, size_t size, void* user);

typedef struct lzcc_compile_callbacks {
    // Diagnostics normally written to stderr. NULL writes to stderr.
    lzcc_write_fn diagnostic;
    // Output normally written to stdout (for example -E). NULL writes to stdout.
    lzcc_write_fn output;
    void* user;
    // Receives the main output bytes when a request sets capture_output.
    lzcc_write_fn artifact;
} lzcc_compile_callbacks;

// Zero-initialize this structure for the defaults; set only the fields you
// need. Counts of zero mean the corresponding pointer may be NULL.
typedef struct lzcc_compile_request {
    const char* const* sources;
    size_t source_count;
    const char* output;  // output path; ignored when capture_output is set
    const char* language;
    const char* entry;   // freestanding entry symbol
    const char* optimization;  // e.g. "-O3"; NULL uses the compiler default

    const char* const* include_dirs;
    size_t include_dir_count;
    const char* const* defines;
    size_t define_count;
    const char* const* undefines;
    size_t undefine_count;
    const char* const* flags;
    size_t flag_count;
    const char* const* link_flags;
    size_t link_flag_count;
    const char* const* library_dirs;
    size_t library_dir_count;
    const char* const* libraries;
    size_t library_count;
    const char* const* exports;
    size_t export_count;
    size_t max_memory;

    int debug;
    int pic;
    int freestanding;
    int compile_only;
    int syntax_only;
    int preprocess;
    int assembly;
    int capture_output;  // deliver the main output to callbacks->artifact

    // In-memory source text, compiled in addition to `sources` (if any).
    // `source_name` is optional and is used in diagnostics and for resolving
    // relative includes; it defaults to "<memory>". NUL-terminated.
    const char* source_text;
    const char* source_name;
    // Emit the raw machine code of one function instead of a normal output.
    // On x86-64 the artifact starts with the function at offset 0; constant
    // pool data referenced by the function is appended and RIP-relative
    // references are patched. Calls, external data, TLS, and asm relocations
    // are rejected.
    const char* emit_function;
} lzcc_compile_request;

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

// Compiles a structured request. The same return statuses apply. If
// capture_output is nonzero, the main output is not written to disk and is
// passed to callbacks->artifact instead.
int lzcc_compile(const lzcc_compile_request* request, const lzcc_compile_callbacks* callbacks);

// Native in-memory JIT modules (currently x86-64 Linux).
//
// Compiles `request` as a relocatable native module, maps its text/rodata/data
// into executable/readable/writable memory, applies relocations, resolves
// runtime/host imports, runs module initializers, and stores an owned module in
// `*image`. The module supports internal helper calls, data and constant pools,
// globals, module initializers, and runtime symbols such as __ftlc_rt_sin when
// a runtime is available. Module finalizers are not run yet; callers should
// keep resources referenced by the module alive until destroy.
//
// `request->source_text`, sources, include dirs, defines, flags, optimization
// and exports are honored. `-fPIC` and `--module-object` are implied. Missing
// symbols are passed to `resolve` when non-NULL, then looked up with
// dlsym(RTLD_DEFAULT) and common libftlc.so locations. Diagnostics go to
// `callbacks->diagnostic` (or stderr when NULL); `callbacks->artifact` is not
// used.
//
// Returns 0 on success, 1 on compile/link errors (including unresolved
// symbols), 2 for invalid arguments/request, and 4 for internal errors or
// unsupported hosts/relocations. On failure `*image` is set to NULL. The image
// must be released with lzcc_jit_destroy and must not be used after that.
typedef void* (*lzcc_jit_symbol_fn)(const char* name, void* user);
typedef struct lzcc_jit_image lzcc_jit_image;

int lzcc_jit_compile(const lzcc_compile_request* request,
                     lzcc_jit_symbol_fn resolve, void* resolve_user,
                     const lzcc_compile_callbacks* callbacks,
                     lzcc_jit_image** image);

// Looks up an exported function or object by symbol name. Returns NULL when
// the image or name is NULL, or the symbol is not exported by this image.
void* lzcc_jit_lookup(const lzcc_jit_image* image, const char* name);

// Unmaps and destroys the image. Returns 0 on success.
int lzcc_jit_destroy(lzcc_jit_image* image);

#ifdef __cplusplus
}
#endif

#endif
