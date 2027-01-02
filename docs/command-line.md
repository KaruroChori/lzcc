# Command line

```sh
ftl-lzcc [options] <file.c|file.cpp|file.o>...   # standalone static compiler
lzcc [options] <file.c|file.cpp|file.o>...   # GCC/Clang-compatible toolchain driver
ftl-lzcc run [options] <file> [args]...          # several files: ftl-lzcc run <files>... -- [args]...
ftl-lzcc upgrade [<version>] [--check] [--force]  # disabled in the fork
ftl-lzcc help [<topic>]
```

The compiler selects its personality from `argv[0]`. `ftl-lzcc` keeps the standalone static default; a
symlink or copy named `lzcc` selects the GCC/Clang-compatible driver. `--driver=ftlc|cc` overrides the
default explicitly, and the low-level `--native-object`/`--runtime-object`/`--module-object` modes
remain available from both names. See the [fork guide](fork.md) for the `lzcc` workflow, native
objects, runtime forwarding, and freestanding builds.

`lzcc` accepts standard GCC/Clang driver options (`-c` for native ELF objects, `-shared` for shared
libraries, `-fPIC`, `-fno-exceptions`, `-fno-rtti`, `-I/-D/-U`, `-L/-l/-Wl`, `-pthread`, dependency and preprocessing flags) and invokes
the system linker (`cc`, or `LZCC_LINKER`) for final links. It supplies the FTLC runtime automatically;
objects produced with `lzcc -c` should be linked with `lzcc` (or explicitly with an FTLC runtime
object). `lzcc -shared` links against the installed `libftlc.so` or an explicit `LZCC_RUNTIME_DIR` cache.

## Runtime symbol forwarding

`lzcc` forwards a default set of runtime symbols to the host libc; control it with
`--forward-profile`, `--forward-symbol`, and `--no-forward`. See the
[fork guide](fork.md#runtime-symbol-forwarding) for the profile format, the default profile, and examples.

## Output

```sh
ftl-lzcc -o app main.c util.c   # a static executable (default name: a.out)
ftl-lzcc -pie -o app main.c     # Linux: a static PIE, loaded at a random address
ftl-lzcc -fdlopen -o app main.c # Linux: a program that can open shared libraries (experimental)
ftl-lzcc -c util.c              # an FTLC source-payload object, for a later ftl-lzcc link only
lzcc -c util.c              # a native ELF object for an lzcc/external link
ftl-lzcc -S main.c              # writes main.s, an assembly listing for reading (needs objdump)
ftl-lzcc -E main.c              # preprocess only
ftl-lzcc -MD -MF dep.d main.c   # make dependencies (also -MMD -MT -MP)
```

`-lm`, `-lpthread`, `-ldl`, `-lstdc++` need nothing with `ftl-lzcc`; any other library: add its sources. With
`lzcc`, standard `-l`/`-L` libraries are passed to the external linker. `-ldl` alone does not make `dlopen` work
on Linux: that takes `-fdlopen` ([shared-libraries.md](shared-libraries.md)).
An object file made by `ftl-lzcc -c` and an archive of them hold the source text, absolute paths and the
`-D` definitions: treat them as source; only `ftl-lzcc` can link them. `lzcc -c` instead produces native ELF
objects for the system linker. To share a program without its source, ship the linked executable.

### Experimental function output

To get one function's machine code before executable linking, give its name and an explicit output path.
Available on ARM64 and x86-64. On x86-64, constant-pool data referenced by the function is appended
and RIP-relative displacements are patched; on ARM64 the function must have no data references.
For example, put this in `margin.cpp` without a `main` function:

```cpp
extern "C" double margin(double price, double cost) {
    return price > 0 ? (price - cost) * 100 / price : 0;
}
```

```sh
ftl-lzcc -O3 --emit-function=margin margin.cpp -o margin.bin
```

The file contains just the emitted instructions (and constant data on x86-64), with no header, symbol
table or runtime initialization. Use a unique, externally visible name. The compiler rejects missing or
ambiguous emitted names and functions that still need call, external data, TLS or assembly relocations
after optimization. This check does not validate ABI compatibility, pointer use or runtime assumptions.
The caller must supply the correct signature and alignment. This mode skips the build cache.

On Apple Silicon and x86-64, the `emit-function.sh` case in the
[lzcc-tests](https://github.com/KaruroChori/lzcc-tests) repository links or maps the bytes into a native
test caller and checks both the results and rejected inputs.

## Speed

```sh
ftl-lzcc main.c                 # optimized: -O3 is the default
ftl-lzcc -O0 main.c             # no optimization; -g alone also picks -O0
ftl-lzcc -Os main.c             # smaller code
ftl-lzcc -j 8 main.c            # threads (default: one per core)
ftl-lzcc --cache main.c         # reuse unchanged compiles (FTLC_CACHE=1: always)
ftl-lzcc --pgo-train='{exe} input.txt' main.c   # profile-guided, in one step
ftl-lzcc --diff-opt main.c      # run at -O0 and -O3 and compare the output
ftl-lzcc --facts=facts.json main.c   # what the optimizer did, as JSON
```

On Linux, `FTLC_UNIT_JOBS=4 ftl-lzcc -j8 -c a.c b.c c.c d.c` compiles up to four of the sources at once (largest
first), each with its share of the threads (here two); `-fsyntax-only` too. The default is one source at a time.
Diagnostics show in the order the command names the sources, and the exit status is the worst. Each source
compiling at once takes its own memory. A command that writes other files (`-o` with `-c`, `-MD`, `--fix`,
`--plugin-out`), reads standard input or names one object twice (`a/x.c b/x.c`) compiles one source at a time.

`-g` adds debug information. On x86-64 Linux at `-O0`, gdb stops at a function or a `file:line`, `bt` shows
names and lines, and locals, arguments and class members print; library types such as `std::string` show their
raw fields.

`--facts=<file>` writes one JSON object, `{"ftlc_facts": 1, "opt": 3, "functions": [...]}`, with an entry for
each function in the program: its `name`, where it is defined (`at`, as `file:line`), its size before and after
optimization (`ir_before`, `ir_after`) and in machine code (`code_bytes`), the calls it inlined (`inlined`), the
calls left and why each was not inlined (`calls`, e.g. `"callee too large (76 > 60 IR instructions)"`), its loops
and whether each was vectorized, or why not (`loops`), and whether it may throw, allocate or make a system call
(`may_throw`, `allocates`, `syscall`: `null`, or the call or instruction that does). `runtime` is `true` for the
standard library's own functions. The program is the same as without `--facts`. The file is written at the link:
with `-c` there is nothing to write.

## Language and target

```sh
ftl-lzcc -std=c17 main.c                    # C standard (default gnu23)
ftl-lzcc -std=c++26 main.cpp                # C++ is C++23; c++26 adds contracts
ftl-lzcc -I inc -D NAME=1 main.c            # headers from inc; define NAME as 1
ftl-lzcc -march=x86-64 main.c               # any x86-64 CPU (default: haswell)
ftl-lzcc -ffast-math main.c                 # relax FP math (FMA, reassociation, finite math)
ftl-lzcc -fsanitize=undefined main.c        # check for undefined behavior at run time
```

## Warnings and diagnostics

```sh
ftl-lzcc -Wall -Wextra main.c       # more warnings
ftl-lzcc -Wno-sign-compare main.c   # one warning off, by the [-W...] name it prints
ftl-lzcc -Werror main.c             # warnings as errors
ftl-lzcc --fix main.c               # apply the suggested fixes, build nothing (--fix-dry-run: a diff)
ftl-lzcc --diagnostics-format=json main.c   # one JSON object per diagnostic
```

See [diagnostics](diagnostics.md).

## Daemonized compiler

```sh
# Start the daemon in the background
lzcc daemon
lzcc daemon --socket /tmp/lzccd.sock --jobs 4
lzcc daemon --foreground --socket /tmp/lzccd.sock   # debug/foreground mode

# Compile through it using an explicit socket or LZCCD_SOCKET
lzcc --socket /tmp/lzccd.sock -O2 main.c -o app
LZCCD_SOCKET=/tmp/lzccd.sock lzcc -O2 main.c -o app
```
