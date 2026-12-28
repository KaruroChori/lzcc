# lzcc

> [!NOTE]
> This repository is a fork of [FTLC](https://github.com/rysana-os/ftlc). The fork's primary platform is x86-64 Linux. Support for other platforms is inherited from upstream and provided as-is; fork-specific features are experimental and there is no expectation of full coverage across platforms for now.

`lzcc` is a fork of [FTLC](https://github.com/rysana-os/ftlc) that adds a GCC/Clang-compatible CLI, an optional shared FTLC runtime, freestanding builds, and plugin pragma hooks to later support OpenMP et. sim.  

## What this fork adds

- **`lzcc` mode**: invoke the compiler as `lzcc` instead of `ftlc` for a GCC/Clang-style workflow with `-c`, `-shared`, standard driver flags, an external system linker, and automatic FTLC runtime linking. Use `--driver=ftlc` or `--driver=cc` to override the personality.
- **Native objects and host interoperability**: compile native ELF objects with `--native-object`, share the runtime with `--runtime-object` / `--external-runtime`, and build PIC modules with `--module-object`. SysV C ABI if mostly implemented for public facing modules, but there might be some rough edges and C++ is behind.
- **Shared `libftlc.so` and DSOs**: `lzcc -shared` builds or reuses a cached shared runtime and links modules against it; `-fPIC` module objects can be loaded with `dlopen` without exporting runtime symbols from the main executable.
- **Runtime symbol forwarding**: forward selected runtime symbols to host libc or custom symbols with `--forward-profile`, `--forward-symbol`, and `--no-forward`. A default `libc` profile is embedded in the driver to allow interop with native stuff.
- **Freestanding builds**: `-ffreestanding` (and no-runtime aliases) omits the hosted runtime, provides a minimal freestanding prelude, supports custom entries with `-e`/`--entry`, runtime-free native objects, and bare WebAssembly modules on x86-64/AArch64 Linux and WASI.
- **Plugin pragmas and OpenMP stub**: plugins can claim and handle `#pragma` / `_Pragma` names; the plugin-enabled builds (`lzcc-plugins` / `ftlc-plugins`) include a serial OpenMP pragma stub.
- **Experimental C++26 reflection**: `-std=c++26 -freflection` enables `<meta>`, `^^` type reflection, `[: :]` splices, `[[=...]]` annotations, `template for`, and consteval reflection queries. The tested subset has been validated on real projects (including `reflite` and `mcpp`); this is not yet the complete C++26 reflection standard.
- **Fork-managed updates**: `ftlc upgrade` is disabled because updates come from the fork.

See [Fork guide](docs/fork.md) for examples, environment variables, and current limitations.

## Build

Build and install the fork with stock xmake:

```sh
xmake
xmake install -o ~/.local
```

This installs `lzcc`, the `ftlc` compatibility symlink, and their plugin-enabled variants (`lzcc-plugins` and `ftlc-plugins`). See [docs/build.md](docs/build.md) for the manual staged build and xmake options. The driver selects its personality from `argv[0]`; a symlink or copy named `lzcc` enables the GCC/Clang-compatible workflow:

```sh
ln -sf build/stage2 build/lzcc
./build/lzcc hello.c -o hello
```

For xmake projects that use lzcc as their compiler, see [Using lzcc with Xmake](docs/fork.md#using-lzcc-with-xmake).

The upstream FTLC installer (`curl https://ftlc.sh`) installs upstream binaries, not the fork features described in [docs/fork.md](docs/fork.md).

## About FTLC

FTLC is a fast C23 and C++23 compiler with its own runtime and library.

- Tested against GCC and Clang on tens of millions of programs and real-world projects.
- Zero dependencies; static executables for x86-64 Linux (best support), arm64 Linux, macOS, Windows and WebAssembly (WASI).
- Optimizes by default and compiles on all cores, direct to machine code.
- Clear diagnostics with auto-fixes, built-in lints, and JSON form for tools.
- Make it your own: [plugins](docs/plugins.md) fuse into the compiler and run at native speed. They can read files, check types, generate code, and add syntax and errors of their own.

## More

- [Fork guide](docs/fork.md): `lzcc`, native objects, runtime forwarding, freestanding builds, and limitations
- [Start here](docs/start-here.md)
- [Command line](docs/command-line.md)
- [Build from source](docs/build.md)
- [How FTLC differs from GCC and Clang](docs/differences.md)
- [Plugins](docs/plugins.md)
- [Library additions](docs/library.md)
- [Targets](docs/targets.md)
- [Changes](docs/changes.md)

## License

MIT, with a runtime exception: programs you compile with FTLC are yours. A few math routines are from LLVM and Arm, under Apache 2.0 with LLVM exceptions ([LICENSE](LICENSE)).

FTLC and its logo are trademarks of Rysana, Inc.; please give a modified version a different name.
