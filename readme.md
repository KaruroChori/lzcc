# FTLC

## Changes over mainline

lzcc is a fork of upstream FTLC. Keep this section up to date: every change made here relative to
mainline gets an entry, newest first, saying what changed, why, and where (branch/date/doc).

- **2026-12-27 — freestanding headers, helpers and AArch64 Linux (`feature/freestanding-workflow`)**: `-ffreestanding`
  now injects a dedicated minimal freestanding prelude instead of the hosted runtime: C/C++ freestanding types
  (`stddef`/`stdint`/`stdarg`/`limits`/`stdbool`/`float`/`stdalign`/`stdnoreturn`/`stdatomic`), `NULL`,
  `offsetof`, and private fallback helpers for `memcpy`/`memmove`/`memset`/`memcmp`/`memchr`/`strlen`,
  bit builtins (`clz`/`ctz`/`popcount`/`mulhi`) and `__int128` arithmetic. Valid custom entries (`-e`),
  sections and external `ld -T` + `objcopy -O binary` workflows work from freestanding ELF/native objects
  without OS syscalls or the hosted runtime. Freestanding static ELF now also targets AArch64 Linux, and
  WebAssembly (`wasm32`/`wasm64`) emits bare freestanding modules with no WASI startup or automatic imports,
  exporting the `-e` entry (default `_start`) and `memory`; other targets are rejected with a diagnostic.
  Hosted-only helpers (x87 `long double`, complex, exceptions, threads, allocation/stdio) are not included
  and report a clear error, and `--native-object` remains x86-64 Linux only.
- **2026-12-27 — temporary OpenMP pragma plugin (`feature/omp-plugin`)**: `plugins/omp/omp.cpp`
  claims `omp` pragmas and silently drops `#pragma omp` / `_Pragma("omp ...")`, leaving code
  serial while `omp-stub` supplies the headers/API for now. Built into `ftlc-plugins` by default.
- **2026-12-27 — freestanding mode (`feature/freestanding`)**: `-ffreestanding` (also
  `--no-runtime`, `-nostdlib`, `-nodefaultlibs`, `-nostartfiles`) skips the embedded runtime and
  library prelude, sets `__STDC_HOSTED__` to 0, and links a static ELF with the entry from
  `-e`/`--entry` (default `_start`) instead of the hosted startup. With `--native-object`, it
  instead emits a runtime-free ELF `ET_REL` object (no `main`/startup/runtime; external user
  functions are global symbols and undefined C calls are imports) usable with `ld`,
  `cc -nostdlib`, and linker scripts. Originally x86-64 Linux only; now extended to AArch64 Linux as
  described above; hosted default is unchanged.
- **2026-12-27 — native object linking (`feature/native-object`)**: x86-64 Linux `--native-object`
  emits one relocatable ELF object for the system linker (`cc -no-pie ...`) so external C libraries
  (SDL3, Vulkan, etc.) can be linked. The FTLC runtime stays private; `import_name`/`export_name`
  expose a SysV C ABI for scalars, data pointers, structs by value (including stack-passed and
  mixed INTEGER/SSE aggregates) and C variadics (SysV `va_list`, register save area and `%al`),
  and pthreads, `dlopen`/`dlsym` and `exit` delegate to the host libc. The C ABI compatibility mode
  is separate from the legacy hosted ABI and also applies to `-ffreestanding` object output. The
  default hosted build remains static and keeps the existing internal ABI.
- **2026-12-27 — disable autoupdate (`feature/disable-update`)**: the `upgrade` command is disabled and
  reports that lzcc is updated from the fork; the upgrade implementation in
  `src/driver/upgrade.cpp` is kept but unreachable.
- **2026-12-27 — plugin pragma hooks (`feature/pragma-hooks`)**: plugins can claim `#pragma` /
  `_Pragma` names with `.pragmas` and handle them with `.pragma` (`PragmaIn { name, text, full, pos }`).
  Both `#pragma` and `_Pragma` (including macro-generated `_Pragma`) are dispatched during
  preprocessing; line splicing and comment removal happen before the hook, plugin support
  code/headers and `--plugin-trace` apply, and `Out::code` / `Out::string` emit code at the pragma.
  See [docs/plugins.md](docs/plugins.md#pragmas-pragma-and-_pragma-hooks).

FTLC is a fast C23 and C++23 compiler with its own runtime and library.

- Tested against GCC and Clang on tens of millions of programs and real-world projects.
- Zero dependencies; static executables for x86-64 Linux (best support), arm64 Linux, macOS,
  Windows and WebAssembly (WASI).
- Optimizes by default and compiles on all cores, direct to machine code.
- Clear diagnostics with auto-fixes, built-in lints, and JSON form for tools.
- Make it your own: [plugins](docs/plugins.md) fuse into the compiler and run at native speed.
  They can read files, check types, generate code, and add syntax and errors of their own.

## Install

```sh
curl -fsSL https://ftlc.sh | bash
```

This release has binaries for x86-64 (2013+) Linux and, experimental, arm64 Linux and macOS on Apple silicon. On other machines, [build from source](docs/build.md).

## More

- Docs: [start here](docs/start-here.md)
- News: [rysana.com/ftlc/news](https://rysana.com/ftlc/news)
- Issues: [rysana.com/ftlc/issues](https://rysana.com/ftlc/issues)

## License

MIT, with a runtime exception: programs you compile with FTLC are yours. A few math routines are from LLVM and
Arm, under Apache 2.0 with LLVM exceptions ([LICENSE](LICENSE)).

FTLC and its logo are trademarks of Rysana, Inc.; please give a modified version a different name.
