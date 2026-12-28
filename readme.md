<p align="center"><img src="logo.svg" width="128" alt="lzcc logo"></p>

# lzcc — lazy c compiler

`lzcc` is a fork of [FTLC](https://github.com/rysana-os/ftlc), a fast C23 and C++23 compiler. It keeps FTLC's
single-binary runtime and compiler core, and adds a GCC/Clang-style driver, native object interoperability,
shared runtimes, freestanding builds, plugins, newer C/C++ extensions, and repository-backed `#include`s.

The fork's primary platform is **amd64 / x86-64 Linux**. Other targets inherit upstream support and are
experimental. There is no expectation that every fork feature works on every target yet.

Website: [karurochori.github.io/lzcc](https://karurochori.github.io/lzcc/) ·
Tests: [KaruroChori/lzcc-tests](https://github.com/KaruroChori/lzcc-tests)

## Features this fork adds

| Feature | What it adds |
|---|---|
| **`lzcc` driver** | GCC/Clang-compatible CLI: `-c`, `-shared`, `-fPIC`, `-O*`, `-I/-D/-U`, external system linker, automatic runtime linking. |
| **Native objects & host callbacks** | `--native-object`, `--runtime-object`, `--external-runtime`, `--module-object`; SysV C ABI imports/exports and C callback bridging. |
| **Shared runtime & DSOs** | Cached `libftlc.so`, `lzcc -shared`, and loadable `-fPIC` modules without re-exporting runtime symbols. |
| **Runtime symbol forwarding** | Forward selected runtime symbols to host libc or custom symbols with `--forward-profile`, `--forward-symbol`, `--no-forward`. |
| **Freestanding builds** | `-ffreestanding`, custom entries (`-e`), minimal freestanding prelude, runtime-free native objects, and bare WASM modules. |
| **Plugin pragmas** | Plugins can claim `#pragma` / `_Pragma` names; the default plugin build includes a serial OpenMP stub. |
| **C/C++ extensions** | C `defer` (ISO/IEC TS 25755), `constexpr` array elements in C static initializers, fast-math, and experimental C++26 reflection (`-std=c++26 -freflection`). |
| **Git includes (plugin)** | Fetch headers directly from git repositories: `#include <git:repo@ref#include/path.hpp>` with local caching; built as a plugin on the include-prefix hook. |
| **Xmake support** | Stock `xmake` build/install and an installable `lzcc` xmake toolchain. |
| **Fork-managed updates** | `ftlc upgrade` is disabled; updates come from this fork. |

See the [Fork guide](docs/fork.md) for flags, examples, and current limitations.

## Platform support

| Platform | Status | Notes |
|---|---|---|
| **amd64 / x86-64 Linux** | **Primary** | Released binary; native objects, shared runtime, plugins, freestanding, and tested by CI-style suites. |
| **arm64 / AArch64 Linux** | Experimental | Released upstream binary; fork-specific features are not yet validated end-to-end. |
| **arm64 / Apple silicon macOS** | Experimental | Inherited from upstream; fork-specific features are not yet validated. |
| **RISC-V 64 (RVA23 Linux)** | Experimental | On the [`feature/riscv-backend`](https://github.com/KaruroChori/lzcc/tree/feature/riscv-backend) branch; built from source. |
| **WebAssembly (WASI wasm32/wasm64)** | Experimental | Cross/freestanding target; browser demos are on the website. |
| **x86-64 Windows** | Experimental | Inherited from upstream; fork-specific features are not yet validated. |

Each target builds its own compiler binary (there is no `-target` flag); see [Targets](docs/targets.md) and
[Building from source](docs/build.md).

## Build and install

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
- [Changes](docs/changes.md)

## About FTLC

FTLC is a fast C23 and C++23 compiler with its own runtime and library. It compiles directly to machine code,
optimizes by default, and uses all cores. The upstream project has its own documentation and issue tracker at
[rysana-os/ftlc](https://github.com/rysana-os/ftlc).

## Licence

MIT, with a runtime exception: programs you compile with lzcc/FTLC are yours. A few math routines come from LLVM
and Arm under Apache 2.0 with LLVM exceptions ([LICENSE](LICENSE)). FTLC and its logo are trademarks of Rysana,
Inc.; this fork uses the separate name `lzcc` (“lazy c compiler”).
