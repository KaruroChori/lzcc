<p align="center"><img src="./assets/logo.svg" width="128" alt="lzcc logo"></p>

# lzcc

`lzcc` is a fork of [FTLC](https://github.com/rysana-os/ftlc), a fast C23 and C++23 compiler.  
When I say fast, I really mean it! We are talking about 1/1.5 orders of magnitude of difference compared to GCC/Clang (scaling depends on the number of cores available).  

It keeps FTLC's single-binary runtime and compiler core, and adds a GCC/Clang-style interface, interoperability with code compiled with other toolchains, freestanding support, and so much more.   
A more comprehensive list down below.  

The fork's primary platform is `amd65 Linux`. Other targets inherit upstream support and are experimental, but we are doing our best to make them work as well.  
Right now `arm64 Linux` has only partial SIMD NEON support; compared to GCC builds are far behind.  
WASM suppport works, as shown at [karurochori.github.io/lzcc](https://karurochori.github.io/lzcc/) but it required some fixes to remove some heavy memory leaks.  

There is a testsuite inherited from a different fork at [KaruroChori/lzcc-tests](https://github.com/KaruroChori/lzcc-tests).

## Features this fork adds

| Feature | What it adds |
|---|---|
| **`lzcc`** | GCC/Clang-compatible CLI: `-c`, `-shared`, `-fPIC`, `-O*`, `-I/-D/-U`, external system linker, automatic runtime linking. |
| **Native objects & host callbacks** | `--native-object`, `--runtime-object`, `--external-runtime`, `--module-object`; SysV C ABI imports/exports and C callback bridging. |
| **Shared runtime & DSOs** | Cached `libftlc.so`, `lzcc -shared`, and loadable `-fPIC` modules without re-exporting runtime symbols. |
| **Runtime symbol forwarding** | Forward selected runtime symbols to host libc or custom symbols with `--forward-profile`, `--forward-symbol`, `--no-forward`. |
| **Freestanding builds** | `-ffreestanding`, custom entries (`-e`), minimal freestanding prelude, runtime-free native objects, and bare WASM modules. |
| **fast-math** | |
| **C++26 reflections** | Not complete yet but enough to cover some of my projects |
| **C/C++ extensions** | C `defer` (ISO/IEC TS 25755), `constexpr` array elements in C static initializers |
| **Support of pragmas in plugin** | Plugins can claim `#pragma` / `_Pragma` names; the default plugin build includes a serial OpenMP stub. |
| **Git includes (plugin)** | Fetch headers directly from git repositories: `#include <git:repo@ref#include/path.hpp>` with local caching; built as a plugin on the include-prefix hook. |
| **Xmake support** | `xmake` build/install and an installable `lzcc` xmake toolchain for consumption. |

See the [Fork guide](docs/fork.md) for flags, examples, and current limitations.

## Platform support

| Platform | Status | Notes |
|---|---|---|
| **amd64 / x86-64 Linux** | **Primary** | Released binary; native objects, shared runtime, plugins, freestanding, and tested by CI-style suites. |
| **arm64 / AArch64 Linux** | Experimental | Precompiled release binary; fork-specific features are not yet validated end-to-end. |
| **arm64 / Apple silicon macOS** | Experimental | Precompiled release binary; fork-specific features are not yet validated. |
| **RISC-V 64 (RVA23 Linux)** | Experimental | On the [`feature/riscv-backend`](https://github.com/KaruroChori/lzcc/tree/feature/riscv-backend) branch; built from source. |
| **WebAssembly (WASI wasm32/wasm64)** | Experimental | Precompiled WASI-hosted compiler modules; cross/freestanding target, browser demos on the website. |
| **x86-64 Windows** | Experimental | Precompiled release binary; fork-specific features are not yet validated. |

Each target builds its own compiler binary (there is no `-target` flag); see [Targets](docs/targets.md) and
[Building from source](docs/build.md).

## Build and install

Precompiled binaries for all supported targets (normal and plugin-enabled) are attached to
[GitHub Releases](https://github.com/KaruroChori/lzcc/releases); see [Install](docs/install.md) for asset names.
Each release includes a `checksums.txt`.

With [xmake](https://xmake.io/):

```sh
xmake
xmake install -o ~/.local
```

This installs `lzcc`, the `ftlc` compatibility symlink, and their plugin-enabled variants
(`lzcc-plugins`, `ftlc-plugins`). See [docs/build.md](docs/build.md) for the manual staged bootstrap and
cross-compiler builds.

## Quick examples

```sh
# GCC/Clang-style driver
lzcc main.c -o app
lzcc -c util.c -o util.o
lzcc -shared -fPIC -o libmod.so mod.c

# Shared runtime + DSOs
LZCC_RUNTIME_DIR="$PWD/cache" lzcc -shared -fPIC lib.cpp -o libfoo.so

# Native object for the system linker
ftlc --native-object app.c -o app.o
cc -no-pie app.o -lm -lpthread -ldl -o app

# Freestanding bare module
ftlc -ffreestanding -e _start -Wl,--export=entry -Wl,--max-memory=65536 app.c -o app.wasm

# C defer (TS 25755)
lzcc -std=gnu23 demo.c -o demo
```

Git include example:

```c
#include <git:github.com/KaruroChori/kd3@da0866e8c73f1e33eec4e3f88261725f81da0ddf#include/kd3/kd3.hpp>
```

Git includes are provided by the `git` plugin in `ftlc-plugins` / `lzcc-plugins` (or add `plugins/git/git.cpp` to a
plugin build). The fetched repository is cached under `$LZCC_GIT_CACHE` / `~/.cache/lzcc/git`; see
[Git includes](docs/fork.md#git-includes).

## Documentation

- [Fork guide](docs/fork.md): `lzcc`, native objects, forwarding, freestanding, plugins, reflection, git includes
- [Building from source](docs/build.md): bootstrap, xmake, cross targets
- [Command line](docs/command-line.md)
- [Targets](docs/targets.md)
- [Differences from GCC and Clang](docs/differences.md)
- [Library additions](docs/library.md)
- [Compiler library API](docs/library-api.md)
- [Changes](docs/changes.md)

## About FTLC

FTLC is a fast C23 and C++23 compiler with its own runtime and library. It compiles directly to machine code,
optimizes by default, and uses all cores. The upstream project has its own documentation and issue tracker at
[rysana-os/ftlc](https://github.com/rysana-os/ftlc).

## Licence

Upstream FTLC code is MIT licensed, with a runtime exception: programs you compile with lzcc/FTLC are yours.
The lzcc fork's additions and modifications are LGPL-3.0-or-later; see [LICENSE](LICENSE) for the split and
`LICENSES/` for the LGPL and GPL texts. A few math routines come from LLVM and Arm under Apache 2.0 with LLVM
exceptions. FTLC and its logo are trademarks of Rysana, Inc.; this fork uses the separate name `lzcc` (“lazy c
compiler”).
