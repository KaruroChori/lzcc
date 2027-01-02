> [!NOTE]  
> This document is about upstream fltc, it does not fully apply to us. It will be reviewed at a later time.

# Install, upgrade, remove

The fork disables self-update: `ftl-lzcc upgrade` reports that lzcc is updated from the fork.

## Precompiled fork binaries

Precompiled binaries for every supported target are attached to the fork's
[GitHub Releases](https://github.com/KaruroChori/lzcc/releases). Each release includes `checksums.txt` with the
SHA-256 of every uploaded binary.

| Target | Standard | Compact | Notes |
|---|---|---|---|
| `amd64-linux` | `lzcc-amd64-linux` | `lzcc-amd64-linux-compact` | Primary target. |
| `amd64-linux-cuda` | `ftl-lzcc-amd64-linux-cuda` | `ftl-lzcc-amd64-linux-cuda-compact` | Experimental CUDA compiler. |
| `arm64-linux` | `lzcc-arm64-linux` | `lzcc-arm64-linux-compact` | Experimental. |
| `arm64-macos` | `lzcc-arm64-macos` | `lzcc-arm64-macos-compact` | Experimental; Apple silicon. |
| `amd64-windows` | `lzcc-amd64-windows.exe` | `lzcc-amd64-windows-compact.exe` | Experimental. |
| `wasm32-wasi` | `ftl-lzcc-wasm32-wasi.wasm` | `ftl-lzcc-wasm32-wasi-compact.wasm` | WASI-hosted compiler module; needs a runtime with simd128, tail calls and exception handling. |
| `wasm64-wasi` | `ftl-lzcc-wasm64-wasi.wasm` | `ftl-lzcc-wasm64-wasi-compact.wasm` | As wasm32-wasi, plus memory64. |

`-compact` binaries use LZ4 compression for the embedded runtime sources and pre-lexed library image: they are roughly 30% smaller, at the cost of slower startup and higher peak memory.

Desktop binaries named `lzcc-*` select the GCC/Clang-compatible driver automatically. Copy or rename one to
`ftl-lzcc` to select the standalone `ftl-lzcc` personality. Every release binary includes the default plugin set
(data: JSON/CSV/TOML, regex, omp, git, interp, layout). The WASI-hosted compilers have no `lzcc` driver, so they
are named `ftl-lzcc-*`; pass them to a WASI runtime such as Wasmtime.

The standalone `ftl-lzcc` personality carries its runtime; the `lzcc` driver needs the FTLC runtime object files
(`libftlc.o`/`libftlc.a`). Either install the toolchain with `xmake install`, or let the driver build and reuse it
in an explicit cache directory on first use:

```sh
LZCC_RUNTIME_DIR="$HOME/.cache/lzcc-runtime" lzcc main.c -o app
```

If no runtime is found, the driver's error message reports the missing file and the same two options.

## Fork build

Build the compiler from the fork's source with [build from source](build.md). The compiler chooses its
personality from `argv[0]`: `ftl-lzcc` is the standalone static compiler, while a symlink or copy named
`lzcc` selects the GCC/Clang-compatible driver. See the [fork guide](fork.md) for `lzcc`, native
objects, runtime forwarding, and freestanding workflows.

## Upstream FTLC releases

The upstream release files are under `https://rysana.com/ftlc/releases/<version>/`. The upstream
installers below install upstream `ftlc`, not the fork features described in the [fork guide](fork.md).

The upstream release has binaries for x86-64 (2013+) Linux and, experimental, arm64 Linux, macOS on
Apple silicon and x86-64 Windows, and FTLC as a WebAssembly module (`ftlc-wasm64-wasi.wasm`,
`ftlc-wasm32-wasi.wasm`: experimental; the installer does not fetch them). The x86-64 `ftlc` needs a
CPU with AVX2 and BMI2: Intel Haswell (2013) or AMD Excavator, or newer; the arm64 Linux one runs on
every ARMv8.0 CPU (Cortex-A53 and newer, Raspberry Pi 3 and newer).

```sh
curl -fsSL https://ftlc.sh | bash   # install the newest upstream release in ~/.ftlc/bin
irm https://ftlc.sh/install.ps1 | iex   # Windows (PowerShell): in %LOCALAPPDATA%\ftlc\bin
```

Upstream upgrade commands:

```sh
ftlc upgrade   # the newest upstream release (disabled in the fork)
```

```sh
rm -rf ~/.ftlc ~/.cache/ftlc   # remove FTLC and its compile cache
```


