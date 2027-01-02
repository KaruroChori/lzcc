<!--
SPDX-License-Identifier: LGPL-3.0-or-later
Copyright (c) 2026 karurochari
Copyright (c) 2026 lazy-eggplant
-->

> [!NOTE]  
> This document is most surely correct but LLM written slop. It will be made readable by humans soon TM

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
may be `NULL`, except when `capture_output` is set, which requires `callbacks->artifact`.

`lzcc_compile_abi_version()` returns `LZCC_COMPILE_ABI_VERSION`. Check that it matches the header's
version before calling `lzcc_compile`; the request layout is versioned with the ABI.

C++ callers can include `<lzcc/compile.hpp>`, which provides `lzcc::compile(argv)` and returns a
`CompileResult` containing the status, captured diagnostics and captured stdout:

```cpp
#include <lzcc/compile.hpp>

auto result = lzcc::compile({"ftlc", "-O2", "main.cpp", "-o", "app"});
if (!result.ok()) {
    // result.diagnostics has the compiler output
}
```

## Structured requests and in-memory output

`lzcc_compile` takes a zero-initialized `lzcc_compile_request` instead of an argument
vector. Set only the fields you need:

```c
lzcc_compile_request request = {0};
const char* sources[] = {"main.cpp", "util.cpp"};
request.sources = sources;
request.source_count = 2;
request.output = "app";
request.optimization = "-O2";
request.include_dirs = (const char*[]){"include"};
request.include_dir_count = 1;
request.defines = (const char*[]){"NDEBUG"};
request.define_count = 1;

lzcc_compile_callbacks callbacks = {0};
callbacks.diagnostic = on_diagnostic;
int status = lzcc_compile(&request, &callbacks);
```

Set `capture_output = 1` to suppress the output file and receive its bytes through
`callbacks.artifact` instead. `CompileResult::artifact` exposes the same path in C++:

```cpp
lzcc::CompileRequest request;
request.add_source("main.cpp");
request.optimization = "-O3";
request.capture_output = true;
auto result = lzcc::compile(request);
// result.artifact holds the output bytes for the chosen mode
```

The artifact format depends on the output mode: a normal compile returns the executable or module,
`compile_only` returns an object, and `--native-object`/`--module-object` in `flags` produce ELF
objects. With `capture_output = 1`, `-E`/`preprocess` output also goes to `artifact` rather than
`callbacks->output`.

### In-memory sources

For generated code, set `source_text` instead of writing a temporary file. `source_name` is optional
and is used in diagnostics and for resolving relative includes; it defaults to `"<memory>"`.

```c
lzcc_compile_request request = {0};
request.source_text = "double square(double x) { return x * x; }";
request.source_name = "generated.c";
request.optimization = "-O3";
request.capture_output = 1;
// compile_request(&request, ...) compiles generated.c without touching disk
```

The C++ wrapper has `request.set_source_text(source, name)`. A `source_text` source is compiled in
addition to any paths in `sources`.

### Raw functions for JIT

Set `emit_function` to compile one function to a self-contained machine-code buffer. On x86-64 the
function entry is at offset 0; constant-pool data referenced by RIP-relative operands is appended to
the buffer after the code and the displacements are patched. Map the whole artifact as executable
and readable, then cast the base address to the function's signature:

```cpp
lzcc::CompileRequest request;
request.set_source_text(
    "double eval(double x, double y) { return x * x + 3.0 * y - 1.0; }",
    "calc.c");
request.set_emit_function("eval");
request.optimization = "-O3";
request.capture_output = true;
auto result = lzcc::compile(request);
// mmap(result.artifact) and call it as double (*)(double, double)
```

The function must not need calls, external data, TLS, or assembly relocations. AArch64 currently
supports only relocation-free functions. `emit_function` can be combined with `freestanding` to skip
the hosted runtime. This check does not validate ABI compatibility, pointer use, or runtime
assumptions; the caller supplies the correct signature and keeps the mapped memory alive while the
function is in use.

### Native JIT modules

`lzcc_jit_compile` is the full in-memory native JIT path (x86-64 and AArch64 Linux). It compiles a
structured request into a relocatable native module, maps its text/rodata/data with the right
`mprotect` permissions, applies relocations, resolves runtime/host imports, runs module initializers,
and returns an owned `lzcc_jit_image`:

```c
static void* resolve_symbol(const char* name, void* user) {
    // Optional custom resolution; return NULL to fall back to host/runtime lookup.
    return NULL;
}

lzcc_jit_image* image = NULL;
lzcc_compile_request request = {0};
request.source_text =
    "#include <math.h>\n"
    "double eval(double x) { return sin(x) + sqrt(fabs(x)); }\n";
request.source_name = "eval.c";
request.optimization = "-O3";

int status = lzcc_jit_compile(&request, resolve_symbol, NULL, &callbacks, &image);
if (status == 0) {
    double (*eval)(double) = (double (*)(double))lzcc_jit_lookup(image, "eval");
    double y = eval(1.5);
    lzcc_jit_destroy(image);
}
```

The C++ wrapper provides `lzcc::jit_compile(request, resolve, resolve_user)`, returning a
`JitResult` with `status`, `diagnostics`, `output`, and a movable `lzcc::JitImage`:
`result.image.lookup("eval")`, `result.image.valid()`, `result.image.reset()`.

Unlike the leaf-only `emit_function` path, JIT modules support:

- calls to lzcc runtime functions (for example `__ftlc_rt_sin`, `__ftlc_rt_strlen`, `__ftlc_rt_puts`);
- constant pools, `.rodata`, writable globals, strings, and common symbols;
- multiple functions, helper calls, function-pointer tables, and internal relocations;
- host-callable scalar/pointer entry points generated by the native module-object backend
  (full aggregate and varargs host ABI bridging is x86-64-only for now);
- `.init_array` initializers;
- runtime page-size-aware layout and protection (including 64 KiB AArch64 Linux pages).

Undefined symbols are first passed to the optional resolver callback, then looked up with
`dlsym(RTLD_DEFAULT)` and common `libftlc.so` locations (`libftlc.so`, `$LZCC_RUNTIME_DIR/libftlc.so`,
or the runtime already loaded as a dependency of the library). For runtime-heavy modules ensure the
host has `libftlc.so` available, or supply a resolver. Forwarded symbols (`--forward-symbol=sin=sin`)
appear as their host names and can resolve to host libc/libm through the same path.

Current limitations: thread-local storage relocations are rejected; module finalizers
(`.fini_array`) are not run on destroy yet, so keep runtime resources referenced by the module alive
until `lzcc_jit_destroy`; and the compiled code is limited to the relocation subset emitted by lzcc
native objects (x86-64 `PC32`/`PLT32`/`GOTPCREL`/absolute relocations, or AArch64
`ADRP`/`ADD_LO12`/`CALL26`/`ABS64` relocations).

For WebAssembly or other targets that take linker exports, use `request.exports` and
`request.max_memory`; they become `-Wl,--export=...` and `-Wl,--max-memory=...`.

## Building a library module

A native shared library can be built from the unity source with `LZCC_LIBRARY` defined, which omits
the compiler's `main`:

```sh
g++ -std=c++23 -O2 -fPIC -shared -DLZCC_LIBRARY -Isrc -Ibuild/gen src/unity.cpp -o liblzcc.so -ldl
```

The generated `build/gen` files are the same ones used by the normal bootstrap build (`mkembed` and
`mkimage`); see [Building from source](build.md).

The optional `-ldl` is needed on older glibc releases for the JIT symbol resolver.

On x86-64 Linux, `lzcc` can also build the shared library itself once `build/gen` is current; the
compiler's unity build uses non-local polymorphic classes, so the C++ object-mode override is needed:

```sh
LZCC_RUNTIME_DIR="$PWD/cache" lzcc --allow-cross-tu-virtual -std=c++23 -O2 \
    -fPIC -shared -DLZCC_LIBRARY -Isrc -Ibuild/gen src/unity.cpp -o liblzcc.so
```

The library links against the cached `libftlc.so` in `LZCC_RUNTIME_DIR`; add that directory to the
host library search path (or `-Wl,-rpath`) when linking against it.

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

## Background daemon and client

The main `lzcc`/`ftlc` binary can run as a long-lived Unix-socket daemon and transparently forward
compilations to it:

```sh
# Start the daemon in the background
lzcc daemon
lzcc daemon --socket /tmp/lzccd.sock --jobs 4
lzcc daemon --foreground --socket /tmp/lzccd.sock   # debug/foreground mode

# Compile through it using an explicit socket or LZCCD_SOCKET
lzcc --socket /tmp/lzccd.sock -O2 main.c -o app
LZCCD_SOCKET=/tmp/lzccd.sock lzcc -O2 main.c -o app
```

The default socket is `$XDG_RUNTIME_DIR/lzccd-UID.sock` or `/tmp/lzccd-UID.sock`. If the configured
daemon is reachable, the main binary forwards the standalone compiler invocation and streams
diagnostics/stdout back; otherwise it falls back to local compilation. The daemon runs one job at a
time (the library API is not reentrant), executes each job in the client's working directory, and
writes output files there. `--jobs N` sets `FTLC_JOBS` for the daemon. Stop it with
`SIGINT`/`SIGTERM`; the socket is removed on clean shutdown.

The installed `lzcc-daemon-setup` helper wires the daemon into the systemd user manager on Linux or
launchd on macOS (`lzcc-daemon-setup uninstall` removes it). It uses the service templates installed under
`share/lzcc/` and leaves process management to the platform service manager.

