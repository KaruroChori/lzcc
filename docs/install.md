# Install, upgrade, remove

This fork is built from source; see [build from source](build.md). The fork disables self-update:
`ftlc upgrade` reports that lzcc is updated from the fork.

## Fork build

Build the compiler from the fork's source with [build from source](build.md). The compiler chooses its
personality from `argv[0]`: `ftlc` is the standalone static compiler, while a symlink or copy named
`lzcc` selects the GCC/Clang-compatible driver. See the [fork guide](fork.md) for `lzcc`, native
objects, runtime forwarding, and freestanding workflows.

## Upstream FTLC releases

The upstream release files are under `https://rysana.com/ftlc/releases/<version>/`. The upstream
installers below install upstream `ftlc`, not the fork features described in the [fork guide](fork.md).

The upstream release has binaries for x86-64 (2013+) Linux and, experimental, arm64 Linux, macOS on
Apple silicon and x86-64 Windows. The x86-64 `ftlc` needs a CPU with AVX2 and BMI2: Intel Haswell (2013)
or AMD Excavator, or newer; the arm64 Linux one needs the LSE atomics (ARMv8.1: Cortex-A55 or A76,
Neoverse N1, Graviton2, Raspberry Pi 5, or newer).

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

`curl -fsSL https://ftlc.sh | FTLC_INSTALL=<dir> bash` installs in `<dir>/bin` instead. The cache is in
`$FTLC_CACHE_DIR` when that is set, else in `$XDG_CACHE_HOME/ftlc` when that is.
