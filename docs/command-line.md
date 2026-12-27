# Command line

```sh
ftlc [options] <file.c|file.cpp|file.o>...   # standalone static compiler
lzcc [options] <file.c|file.cpp|file.o>...   # GCC/Clang-compatible toolchain driver
ftlc run [options] <file> [args]...          # several files: ftlc run <files>... -- [args]...
ftlc upgrade [<version>] [--check] [--force]
ftlc help [<topic>]
```

The compiler selects its personality from `argv[0]`. `ftlc` keeps the standalone static default; a
symlink or copy named `lzcc` selects the GCC/Clang-compatible driver. `--driver=ftlc|cc` overrides the
default explicitly, and the low-level `--native-object`/`--runtime-object`/`--module-object` modes
remain available from both names.

`lzcc` accepts standard GCC/Clang driver options (`-c` for native ELF objects, `-shared` for shared
libraries, `-fPIC`, `-I/-D/-U`, `-L/-l/-Wl`, `-pthread`, dependency and preprocessing flags) and invokes
the system linker (`cc`, or `LZCC_LINKER`) for final links. It supplies the FTLC runtime automatically;
objects produced with `lzcc -c` should be linked with `lzcc` (or explicitly with an FTLC runtime
object). `lzcc -shared` links against a cached `libftlc.so` (`LZCC_RUNTIME_DIR` overrides its location).

## Runtime symbol forwarding

The runtime always provides its own implementations, including when built as `libftlc.so`. A consumer
object may instead forward individual runtime symbols to host symbols with `--forward-profile` and
`--forward-symbol`:

```sh
lzcc --forward-profile=libc main.c            # default lzcc profile: dlopen/pthread -> host libc
lzcc --forward-profile=none main.c            # use FTLC runtime implementations
lzcc --no-forward main.c                      # same, without loading the default profile
lzcc --forward-symbol=dlopen=my_dlopen main.c # explicit mapping (wins over profiles)
ftlc --module-object --forward-profile=profiles/libc.forward -o mod.o mod.c
```

`profiles/libc.forward` is a plain text mapping file (`runtime_symbol[=host_symbol]`, one per line,
`#` comments). The default `libc` profile is also embedded in the driver, so copied binaries work
without a `profiles/` directory. Runtime-object builds (`--runtime-object` / `libftlc.so`) ignore
forwarding and keep their own implementations ready.

## Output

```sh
ftlc -o app main.c util.c   # a static executable (default name: a.out)
ftlc -c util.c              # an FTLC source-payload object, for a later ftlc link only
lzcc -c util.c              # a native ELF object for an lzcc/external link
ftlc -S main.c              # writes main.s, an assembly listing for reading (needs objdump)
ftlc -E main.c              # preprocess only
ftlc -MD -MF dep.d main.c   # make dependencies (also -MMD -MT -MP)
```

`-lm`, `-lpthread`, `-lstdc++` need nothing with `ftlc`; any other library: add its sources. With
`lzcc`, standard `-l`/`-L` libraries are passed to the external linker.

An object file (`-c`) and an archive of them hold the source text, absolute paths and the `-D` definitions:
treat them as source; only `ftlc` can link them. To share a program without its source, ship the linked executable.

## Speed

```sh
ftlc main.c                 # optimized: -O3 is the default
ftlc -O0 main.c             # no optimization; -g alone also picks -O0
ftlc -Os main.c             # smaller code
ftlc -j 8 main.c            # threads (default: one per core)
ftlc --cache main.c         # reuse unchanged compiles (FTLC_CACHE=1: always)
ftlc --pgo-train='{exe} input.txt' main.c   # profile-guided, in one step
ftlc --diff-opt main.c      # run at -O0 and -O3 and compare the output
ftlc --facts=facts.json main.c   # what the optimizer did, as JSON
```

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
ftlc -std=c17 main.c                    # C standard (default gnu23)
ftlc -std=c++26 main.cpp                # C++ is C++23; c++26 adds contracts
ftlc -I inc -D NAME=1 main.c            # headers from inc; define NAME as 1
ftlc -march=x86-64 main.c               # any x86-64 CPU (default: haswell)
ftlc -fsanitize=undefined main.c        # check for undefined behavior at run time
```

## Warnings and diagnostics

```sh
ftlc -Wall -Wextra main.c       # more warnings
ftlc -Wno-sign-compare main.c   # one warning off, by the [-W...] name it prints
ftlc -Werror main.c             # warnings as errors
ftlc --fix main.c               # apply the suggested fixes, build nothing (--fix-dry-run: a diff)
ftlc --diagnostics-format=json main.c   # one JSON object per diagnostic
```

See [diagnostics](diagnostics.md).

## Other commands

```sh
ftlc upgrade                    # install the newest release (x86-64 or arm64 Linux, macOS on Apple silicon)
ftlc upgrade --check            # only say whether there is one
```

`ftlc upgrade <version>` installs that release, newer or older. `--force` reinstalls this version, or installs
the latest release when it is older than this one.
