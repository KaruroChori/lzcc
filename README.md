<p align="center"><img src="./assets/logo.svg" width="128" alt="lzcc logo"></p>

# lzcc

`lzcc` is a fast C23 & C++23(26) compiler, fork of [FTLC](https://github.com/rysana-os/ftlc).  
When I say fast, I really mean it! We are talking about 10x to 100x of difference compared to GCC/Clang[^1].  
Most importantly, the actual performance of the final binary are not total trash[^1].  
With O3 with both gcc and lzcc, the drop is around 17% average.  

More precise figures attached to a reproducible pipeline are in the making.  

`lzcc` keeps FTLC's single-binary runtime and compiler core, and adds a GCC/Clang-style interface, [limited interoperability](./docs/interoperability.md) when linking code compiled with other toolchains, freestanding support, JIT support and much more.   
You can se a more comprehensive list of features down below.  

There are also things we decided to keep out of this fork, like the `typescript` engine or the custom library `flt` beyond some basics for debugging.  

The primary target of this fork is `amd64 linux`, with `arm64 linux` trailing slighly behind.  
We also test for wasm build, as they are used in our landing page at [karurochori.github.io/lzcc](https://karurochori.github.io/lzcc/).  
There are no crossbuils being tested in a regular way right now, but they should all work. If not please open a ticket 🙂.  
`amd64 linux cuda` builds stays experimental and are not properly tested for now.  

There is a testsuite inherited from a different fork and further developed at [KaruroChori/lzcc-tests](https://github.com/KaruroChori/lzcc-tests) to include benchmarks to detect regressions.

## Features this fork adds

| Feature | What it adds |
|---|---|
| **`lzcc`** | GCC/Clang-compatible CLI to compile objects compatible with external linkers (SysV C ABI and [limited](./docs/interoperability.md) C++ interop). |
| **Shared runtime** | You can share the fltc runtime across multiple executables at the same time. `-fPIC` works. |
| **Runtime symbol forwarding** | It is possible to forward selected runtime symbols to host libc or custom symbols with `--forward-profile`, `--forward-symbol`, `--no-forward`. |
| **Freestanding builds** | `-ffreestanding` works for those who are into that. |
| **Daemonized service** | Share a `lzcc` server in the background to speed up jobs on small files x6 |
| **JIT** | Just in time generation on linux for arm64 and amd64! |
| **fast-math** | With several different subcommands to toggle indivual features. |
| **C++26 reflections** | Not fully complete yet, but enough to cover all of my projects using reflections |
| **OpenMP pragmas (plugin)** | The default plugin build includes a C and C++ OpenMP subset. Upstream support added later follows a different approach, we will retain our implementation. |
| **Extended support for plugins** | Plugins can generate code. Check the [`fmt` interpolation example](./plugins/interp/example.cpp) to see what is possible. |
| **Git includes (plugin)** | Fetch headers directly from git repositories: `#include <git:repo@ref#include/path.hpp>` with local caching; built as a plugin on the include-prefix hook. |
| **C/C++ extensions** | C `defer` (ISO/IEC TS 25755), `constexpr` array elements in C static initializers |

See the [Fork guide](docs/fork.md) for flags, examples, and current limitations.

## Platform support

| Feature | x86-64 Linux | arm64 Linux | x86-64 Linux CUDA | WebAssembly (WASI) | macOS (arm64) | Windows (x64) |
|---|:---:|:---:|:---:|:---:|:---:|:---:|
| **Core compiler** (`ftl-lzcc`, C23/C++23, fast-math, reflections, C/C++ extensions) | Stable | Experimental | Experimental | Experimental | Experimental | Experimental |
| **`lzcc` driver / external linker** (`-c`, `-shared`, `-fPIC`) | Yes | Experimental | No | No | No | No |
| **Native objects & shared runtime** (`--native-object`, `--runtime-object`, forwarding) | Yes | Experimental | No | No | No | No |
| **Freestanding builds** (`-ffreestanding`) | Yes | Yes | No | Yes | No | No |
| **JIT** (`lzcc_jit_compile`, in-memory codegen) | Yes | Yes | No | No | No | No |
| **Compiler library** (`liblzcc.so`, C ABI) | Yes | Experimental | No | No | No | No |
| **Daemonized service** | Yes | Yes | Experimental | No | Untested | No |
| **OpenMP plugin** | Yes | Yes | Yes | No | Untested | Untested |
| **Git includes & source-generating plugins** | Yes | Yes | Yes | Partial | Untested | Untested |

Legend: **Yes** = supported and tested, **Experimental** = available but still limited or lightly tested, **Partial** = works with restrictions, **Untested** = expected on Unix but not verified, **No** = unavailable on that target.

- Full host C/C++ interoperability (by-value structs, varargs, callbacks across external tools) is currently **x86-64 Linux only**; `arm64 Linux` supports the shared runtime/module workflows and scalar/pointer host entry points experimentally.
- The CUDA target is a separate standalone compiler for NVIDIA GPUs on x86-64 Linux; shared-library and native-object workflows do not apply to it.
- WebAssembly (WASI) has no processes, threads or shared libraries; Git includes resolve from a preloaded cache.
- macOS and Windows are experimental targets inherited from FTLC; Unix-only tooling such as the daemon and `.so` workflows is not fully supported.
- RISC-V 64 Linux lives on the `feature/riscv-backend` branch and is not part of the default release matrix.


## Build and install

Precompiled binaries for all supported targets (normal and plugin-enabled) are attached to
[GitHub Releases](https://github.com/KaruroChori/lzcc/releases); see [Install](docs/install.md) for asset names.
Each release includes a `checksums.txt`.

The prebuilt `lzcc` driver uses the FTLC runtime object files (`libftlc.o`/`libftlc.a`). Before the first driver
build, install the runtime with `xmake install` below, or point `LZCC_RUNTIME_DIR` at a writable cache directory
where `lzcc` can create and reuse it:

```sh
LZCC_RUNTIME_DIR="$HOME/.cache/lzcc-runtime" lzcc main.c -o app
```

The first such build creates the runtime (about a second); later builds reuse it. The standalone `ftl-lzcc`
personality includes its runtime and needs no prestep.

With [xmake](https://xmake.io/):

```sh
xmake f -lzcc_targets=... #all, or any you want.
xmake install -o ~/.local
```

This installs `lzcc` and its `ftl-lzcc` alias with the default plugins, the public headers, the
shared runtime/compiler libraries, and the daemon service setup helper. See [docs/build.md](docs/build.md)
for the manual staged bootstrap and cross-compiler builds.

## Quick examples

```sh
# GCC/Clang-style driver (prebuilt release: set LZCC_RUNTIME_DIR once or install the runtime)
lzcc main.c -o app
lzcc -c util.c -o util.o
lzcc -shared -fPIC -o libmod.so mod.c

# Shared runtime + DSOs
LZCC_RUNTIME_DIR="$PWD/cache" lzcc -shared -fPIC lib.cpp -o libfoo.so

# Native object for the system linker
ftl-lzcc --native-object app.c -o app.o
cc -no-pie app.o -lm -lpthread -ldl -o app

# Freestanding bare module
ftl-lzcc -ffreestanding -e _start -Wl,--export=entry -Wl,--max-memory=65536 app.c -o app.wasm

# C defer (TS 25755)
lzcc -std=gnu23 demo.c -o demo
```

## CMake

A toolchain file is provided at [`tools/cmake/lzcc-toolchain.cmake`](tools/cmake/lzcc-toolchain.cmake):

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/lzcc/tools/cmake/lzcc-toolchain.cmake \
  -DLZCC_COMPILER=/path/to/lzcc
cmake --build build
```

The toolchain enables `--allow-cross-tu-virtual` for C++ object builds and sets both C and C++ compilers to
`lzcc`. It uses the same runtime prestep as the driver above; set `LZCC_RUNTIME_DIR` or install the runtime first.
CMake's `FindOpenMP` works with lzcc's `-fopenmp`. Cross-TU C++ virtual/RTTI support is still an expert opt-in
with known limits; see [interoperability](docs/interoperability.md). For virtual-heavy C++, prefer a whole-program
`lzcc` or `ftl-lzcc` build.

## Documentation

- [Fork guide](docs/fork.md): special features of this fork
- [Building from source](docs/build.md): bootstrap, xmake, cross targets
- [Command line](docs/command-line.md)
- [Targets](docs/targets.md)
- [Differences from GCC and Clang](docs/differences.md)
- [Library additions](docs/library.md)
- [Compiler library API](docs/library-api.md)
- [Changes](docs/changes.md)

## About upstream

FTLC is a fast C23 and C++23 compiler with its own runtime and library. It compiles directly to machine code,
optimizes by default, and uses all cores. The upstream project has its own documentation and issue tracker at
[rysana-os/ftlc](https://github.com/rysana-os/ftlc).

## Licence

Upstream FTLC code is MIT licensed, with a runtime exception: programs you compile with lzcc/FTLC are yours.
The lzcc fork's additions and modifications are LGPL-3.0-or-later; see [LICENSE](LICENSE) for the split and
`LICENSES/` for the LGPL and GPL texts. A few math routines come from LLVM and Arm under Apache 2.0 with LLVM
exceptions. FTLC and its logo are trademarks of Rysana, Inc.; this fork uses the separate name `lzcc` (“lazy c
compiler”).


[^1]: scaling depends on the number of cores available and general nature of the code involved, but even in single core it performs significantly better.
[^2]: on amd64 at least, arm64 is closer to 0.5x of `gcc -O3`. For cuda, limited tests suggest 0.85-1.05 as the typical range.