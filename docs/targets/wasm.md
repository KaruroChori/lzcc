# WebAssembly (WASI)

Experimental: `ftlc-wasm64-wasi` (64-bit memory) and `ftlc-wasm32-wasi` (32-bit memory), WASI preview 1.

- Output: one `.wasm` module.
- No processes, pipes or sockets: using one is a compile error. No threads: `pthread_create` returns `EAGAIN` and
  `std::thread` throws `std::system_error`; `std::async` without a launch policy runs the task.
- The engine needs simd128 (wasm64 also memory64); `-O3` uses tail calls; `longjmp` needs exception handling.
- `long double` has `double`'s precision in 16 bytes. On wasm32, `long`, `size_t` and `intptr_t` are 8 bytes, pointers 4.
- `-Wl,--max-memory=N` sets the module's memory maximum (a multiple of 64 KiB; at most 4 GiB on wasm32): past it
  `malloc` returns NULL.
- No `-S`, `ftlc run` or `--diff-opt`; `-g` writes no debug information.

The compiler can itself be built as a `wasm32-wasi` module using the cross compiler (the same recipe as the other
targets in [Building](../build.md#other-targets)). In that build the `lzcc` driver is not available, so invoke it as
`ftlc`; its setjmp/longjmp handling requires WebAssembly exception handling in the host engine. The git include
plugin does not spawn `git` there and instead resolves headers from a preloaded `$LZCC_GIT_CACHE`.
