<!--
SPDX-License-Identifier: LGPL-3.0-or-later
Copyright (c) 2026 karurochari
Copyright (c) 2026 lazy-eggplant
-->

# Writing build scripts in C++

`include/lzcc/build.hpp` is a small, header-only helper for runnable C++ build scripts. It assumes a
compiler with a GCC/Clang-style command line is available, so it can drive `lzcc`/`ftlc` or a compatible
compiler such as `cc`, `c++`, `gcc`, `g++`, `clang` or `clang++`.

Copy the header next to your script or add the repository's `include/` directory with `-I`:

```sh
ftlc run -I/path/to/lzcc/include build.cpp
```

A script can also start with `#!/usr/bin/env -S ftlc run`. With the `lzcc` driver, compile it as usual
with `lzcc -I/path/to/lzcc/include build.cpp -o build && ./build` (or force the standalone driver with
`lzcc --driver=ftlc run ...`).

## A compile task

```cpp
#include <lzcc/build.hpp>

int main() {
    lzcc::CompileTask app{"lzcc"};          // or "g++", "clang++", ...
    app.set_output("build/app")
       .add_sources({"src/main.cpp", "src/util.cpp"})
       .add_include("include")
       .add_define("NDEBUG")
       .add_flags({"-Wall", "-Wextra"})
       .set_optimization(3);

    auto result = app.run();                // compiler diagnostics go to the terminal
    return result.ok() ? 0 : 1;
}
```

The compiler defaults to `$LZCC`, then `$FTLC`, then `lzcc`. Use `CompileTask{"g++"}` (or
`set_compiler`) to choose another compatible compiler. Common fields are `output`, `sources`, `flags`,
`link_flags`, `include_dirs`, `defines`, `undefines`, `library_dirs`, `libraries`, `language`, `cwd`,
`env`, and the mode switches `compile_only`, `shared`, `preprocess`, `assembly`, `syntax_only`,
`freestanding`, `pic`, `debug` and `optimization`. The `add_*` and `set_*` methods are chainable.

`command()` builds the argument vector (and exposes `argv()` / `to_string()` for logging, caching or
custom execution). `run()` executes it with inherited stdio; `capture()` returns combined stdout and
stderr in `RunResult::output`. `up_to_date()` and `needs_build()` perform a simple output-vs-sources
timestamp check; header dependencies are not tracked.

## Commands directly

`lzcc::Command` is the lower-level command builder. It executes arguments directly without a shell on
POSIX hosts, handles `cwd` and per-command environment overrides, and is useful for link steps, running
tests or generated tools:

```cpp
lzcc::Command cmd;
cmd.program = "build/app";
cmd.args = {"--input", "data.txt"};
cmd.env = {{"LZCC_GIT_CACHE", "build/deps"}};
auto result = cmd.capture();
```

## WASI and custom hosts

WASI cannot spawn processes. On a WASI target `Command::run()`/`capture()` return an error, but the
same build script can install a runner callback to route commands to a host shim (for example, a shim
that runs the compiler as a WASI module against a virtual filesystem):

```cpp
lzcc::RunResult host_run(const lzcc::Command& cmd, void* ctx) {
    // Inspect cmd.argv() or call into the host here.
    return lzcc::RunResult{};
}

void* context = nullptr;
app.set_runner(host_run, context);
auto r = app.run();
```

`command().argv()` and `command().to_string()` are also available for hosts that prefer to execute a
build plan themselves.
