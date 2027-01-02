# Targets

| Target | Status | Page |
|---|---|---|
| amd64 Linux | stable; the released binary | [amd64-linux](targets/amd64-linux.md) |
| arm64 Linux | experimental; a released binary | [arm64-linux](targets/arm64-linux.md) |
| RISC-V 64 Linux (RVA23) | experimental; on `feature/riscv-backend`, built from `src/` | [riscv64-rva23-linux](https://github.com/KaruroChori/lzcc/blob/feature/riscv-backend/docs/targets/riscv64-rva23-linux.md) |
| macOS (Apple silicon) | experimental; a released binary | [arm64-macos](targets/arm64-macos.md) |
| amd64 Windows | experimental; a released binary | [amd64-windows](targets/amd64-windows.md) |
| WebAssembly (WASI) | experimental; released WASI-hosted compiler module, also built from `src/` | [wasm](targets/wasm.md) |

Each target is its own compiler binary; there is no `-target` option. "Experimental" means it passes FTLC's tests
but has had little real use: please [report bugs](https://rysana.com/ftlc/issues). The WebAssembly files are
FTLC itself as a module, for a WASI engine; a compiler that runs on Linux and writes modules is
[built from source](build.md).
