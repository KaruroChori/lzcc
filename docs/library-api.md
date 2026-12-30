<!--
SPDX-License-Identifier: LGPL-3.0-or-later
Copyright (c) 2026 karurochari
Copyright (c) 2026 lazy-eggplant
-->

# Compiler library API

The compiler core can be used in-process through a small C ABI. It is declared in
`include/lzcc/compile.h` and exported by library builds of the compiler (including the WebAssembly
module). The first version wraps the standalone compiler command line, so existing options and
frontend/backend behavior apply, but compilation runs inside the caller instead of a child process.

## API

```c
#include <lzcc/compile.h>

static void diagnostics(const char* data, size_t size, void* user) {
    fwrite(data, 1, size, stderr);
}

int main(void) {
    const char* argv[] = {"ftlc", "-O3", "-Iinclude", "main.cpp", "-o", "app"};
    lzcc_compile_callbacks callbacks = {diagnostics, NULL, NULL};
    return lzcc_compile_args((int)(sizeof(argv) / sizeof(argv[0])), argv, &callbacks);
}
```

`lzcc_compile_args` accepts the standalone compiler's arguments. `argv[0]` is the program name;
the personality is always the standalone compiler (`ftlc`), not the `lzcc` driver, because the
driver needs an external linker and process spawning. Output files are written to disk as usual.

The return value uses the compiler's exit statuses:

- `0`: success (warnings are allowed)
- `1`: errors in the program or link
- `2`: wrong command line
- `4`: internal compiler error

The call does not call `exit` or terminate the host. Diagnostics that would go to stderr are passed to
`callbacks->diagnostic`; output that would go to stdout (for example from `-E`) is passed to
`callbacks->output`. A `NULL` callback writes to the corresponding standard stream. `callbacks` itself
may be `NULL`.

`lzcc_compile_abi_version()` returns `LZCC_COMPILE_ABI_VERSION`.

C++ callers can include `<lzcc/compile.hpp>`, which provides `lzcc::compile(argv)` and returns a
`CompileResult` containing the status, captured diagnostics and captured stdout:

```cpp
#include <lzcc/compile.hpp>

auto result = lzcc::compile({"ftlc", "-O2", "main.cpp", "-o", "app"});
if (!result.ok()) {
    // result.diagnostics has the compiler output
}
```

## Building a library module

A native shared library can be built from the unity source with `LZCC_LIBRARY` defined, which omits
the compiler's `main`:

```sh
g++ -std=c++23 -O2 -fPIC -shared -DLZCC_LIBRARY -Isrc -Ibuild/gen src/unity.cpp -o liblzcc.so
```

The generated `build/gen` files are the same ones used by the normal bootstrap build (`mkembed` and
`mkimage`); see [Building from source](build.md).

For WebAssembly, compile the same source as a WASI reactor module. The API functions carry
`export_name` attributes, so they are exported from the module:

```sh
# Use a host compiler that targets wasm32-wasi (see build.md#other-targets).
build/cross-wasm32-wasi -std=c++23 -O3 -DLZCC_LIBRARY \
    -mexec-model=reactor -Isrc -Ibuild/gen/wasm32-wasi \
    src/unity.cpp -o lzcc-lib.wasm
```

A WebAssembly host instantiates the module, calls `_initialize` once, and can then call
`lzcc_compile_args` repeatedly. The host supplies the WASI filesystem (including the virtual
filesystem in a browser shim) and any additional imports. On WASI, the compiler does not spawn
processes; git includes are resolved from the preloaded `LZCC_GIT_CACHE` as in the normal WASI
compiler build.

Each call resets the compiler's per-invocation diagnostics and option state, so the same module
instance can be reused for multiple builds. Calls are not reentrant or thread-safe; serialize them on
one thread. Compilation itself remains single-threaded on WASI, as in the normal WebAssembly compiler.
