# FTLC

## Changes over mainline

lzcc is a fork of upstream FTLC. Keep this section up to date: every change made here relative to
mainline gets an entry, newest first, saying what changed, why, and where (branch/date/doc).

- **2026-12-27 — `lzcc` 0.4.28 follow-up fixes**: include `-fPIC` in the x64 runtime code-memo key so `ftlc-plugins` emits PIC runtime objects and `lzcc -shared` links; give runtime/prelude static locals and guards deterministic function/source names and emit program-side runtime-template globals as weak definitions so `--external-runtime` resolves C++ header globals; embed the default `libc` forwarding profile as a fallback so a copied `lzcc` binary links without a sibling `profiles/` directory. Verified with kd3 benchmark headers/program, `ftlc-plugins` PIC runtime/shared builds, copied-binary links, Lua 5.4.8, and QuickJS.
- **2026-12-27 — dual CLI `ftlc`/`lzcc` (`feature/native-object-abi`)**: the compiler selects its CLI personality from `argv[0]`. `ftlc` keeps the existing standalone static default; `lzcc` is the GCC/Clang-compatible driver with native ELF objects, `-c`, `-shared`, external system linker (`cc`, overridable with `LZCC_LINKER`), automatic FTLC runtime linking, and standard probing/driver flags. Both expose all low-level modes (`--native-object`, `--runtime-object`, `--external-runtime`, `--module-object`, `--forward-symbol`) and `--driver=ftlc|cc` can override the default explicitly. `lzcc -shared` links against a cached shared `libftlc.so` (`LZCC_RUNTIME_DIR` overrides the cache), and native-object options are grouped in help with fail-fast validation for conflicting/inapplicable flags. Add declarative runtime-symbol forwarding: `profiles/libc.forward` + `--forward-profile=<libc|none|file>` / `--forward-symbol=<runtime>[=<host>]` / `--no-forward`; runtime objects keep their own implementations while consumer objects can forward selected symbols to host libc or custom runtime symbols; removed hardcoded `__ftl_libc_*` host imports and native-object host calls for `dlopen`/pthread/exit.
- **2026-12-27 — native-object ABI and C runtime coverage**: run register/return ABI lowering passes at `-O0` too so aggregate returns (for example runtime `__ftl_u128` helpers) use the same calling convention at every optimization level. `--runtime-object` now also lexes C-only runtime `#ifndef __cplusplus` blocks as C language units (reusing the mixed C/C++ runtime-extras path), so the C++ runtime object provides the full C runtime symbol set rather than relying on per-function prelude hacks; null-check pointer-to-struct callback shadow copies/writebacks before host C ABI calls as well.
- **2026-12-27 — native-object SysV C ABI and optional symbol forwarding**: in C ABI native-object modes, public C runtime functions use SysV conventions; the runtime printf/scanf/wide formatters and scanners accept both the internal packed variadic layout and SysV `va_list` tags, including positional arguments. Add an opt-in `--forward-symbol=<runtime>[=<host>]` mapping so runtime symbols can be forwarded to host libc or another host symbol without hardcoded names in lowering. Hide compiler-generated PIC TLS symbols (`__ftl_tls.*`) and internal C++ names from dynamic exports so shared modules do not interpose on each other under `RTLD_GLOBAL`, and emit PIC jump tables as PC-relative code offsets so `-fPIC --runtime-object` links at `-O1`/`-O2`/`-O3` without text relocations. Verified Lua 5.4.8 and QuickJS 2025-09-13 direct, native, and shared-`libftlc.so` builds at `-O2`/`-O3`, cross-optimization ABI checks, variadic printf/scanf tests without the previous `vsnprintf` shim, and concurrent shared-library/module stress runs.
- **2026-12-27 — shared `libftlc` runtime (`feature/libftlc`)**: `-fPIC --runtime-object` now emits a PIC
  runtime object whose non-identifier symbols are escaped and whose TLS accesses use general-dynamic
  `__tls_get_addr` helpers instead of static TLS. Link it once with `cc -shared -o libftlc.so runtime.o`;
  module objects link against it with `cc -shared ... -lftlc` and load with `dlopen` without the main
  executable exporting runtime symbols or reserving static TLS. Verified C, C++, TLS, callbacks,
  iostream/containers, init/fini lifecycle, and allocator state shared across multiple DSOs.
- **2026-12-27 — native symbol/DSO follow-ups (`feature/native-symbols`)**: `import_name`/`export_name`/
  `import_module` now work on global variables, and `-fcommon` emits ELF common symbols compatible with
  GCC/Clang objects. Function-pointer follow-ups add TLS trampoline slots, inbound variadic raw host
  callbacks, pointer-to-POD callback-field shadow copy/writeback with explicit union rejection, and
  `--module-object` init/fini lifecycle. `-fPIC`/`--shared-object` emit PIC x86-64 ELF module objects using
  GOT/PLT/GOTTPOFF relocations; link them with `cc -shared` against one main-provided `--runtime-object`
  exported with `-rdynamic` to share allocator/TLS/C++ runtime state across `dlopen`ed libraries. A
  standalone `libftlc.so` is implemented on `feature/libftlc` (see above).
- **2026-12-27 — C callbacks and function-pointer bridging (`feature/callbacks`)**: Native-object C ABI
  now converts FTLC function-pointer IDs to raw SysV callback addresses when passing callbacks to host
  imports, native exports and externalized shared-runtime functions, using generated C ABI thunks and
  function-address data relocations. Raw host callbacks are accepted through scalar dispatch fallback,
  including C functions returning callbacks, exported functions taking/returning callbacks, indirect
  calls through imported function-pointer variables, and callbacks stored in by-value POD structs/arrays
  (copied and rewritten recursively before crossing the ABI), while aggregate raw host callbacks are
  called through generated SysV jump trampolines. Mixed internal-ID/raw function-pointer equality is
  normalized through the same conversion helpers. Shared-runtime `atexit`/static destructors and
  `pthread_create` use the same bridge. Remaining gaps: variadic inbound raw callbacks, thread-safe
  trampoline slots, callback fields reached through pointers/unions, and module lifecycle startup.
- **2026-12-27 — shared static runtime for native objects (`feature/shared-runtime`)**: `--runtime-object`
  emits the hosted FTLC runtime once as a native object with `__ftlc_rt_*` symbols; `--external-runtime`
  builds a native object that references that runtime instead of embedding its own copy, and `--module-object`
  builds a main-less PIC library module the same way. Link modules and the runtime object once with
  `cc -no-pie ...` to share allocator, TLS and C++ runtime state across modules; PIC modules can also be
  linked with `cc -shared` against a runtime exported by the main executable (see native-symbols entry).
- **2026-12-27 — freestanding workflow (`feature/freestanding-workflow`)**: `-ffreestanding` now gets a
  runtime-free prelude with freestanding headers and minimal memory/bit/`__int128` helpers, supports custom
  entries/linker scripts and bare wasm modules, and adds AArch64 Linux static ELF; hosted-only runtime
  features report clear errors.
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

This release has binaries for x86-64 (2013+) Linux and, experimental, arm64 Linux, macOS on Apple silicon and x86-64 Windows. On other machines, [build from source](docs/build.md).

## More

- Docs: [start here](docs/start-here.md)
- News: [rysana.com/ftlc/news](https://rysana.com/ftlc/news)
- Issues: [rysana.com/ftlc/issues](https://rysana.com/ftlc/issues)

## License

MIT, with a runtime exception: programs you compile with FTLC are yours. A few math routines are from LLVM and
Arm, under Apache 2.0 with LLVM exceptions ([LICENSE](LICENSE)).

FTLC and its logo are trademarks of Rysana, Inc.; please give a modified version a different name.
