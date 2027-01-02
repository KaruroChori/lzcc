# Raw build

With an installed `ftl-lzcc` on x86-64 Linux, from the release's top directory (on another machine see
[other targets](#other-targets)):

```sh
flags="-std=c++23 -O3 -Wall -Wextra -Wno-unused-parameter"
mkdir -p build/gen
ftl-lzcc -std=c++23 -O3 src/tools/mkembed.cpp -o build/mkembed && build/mkembed src build/gen
ftl-lzcc -std=c++23 -O3 -Isrc -Ibuild/gen src/tools/mkimage.cpp -o build/mkimage
build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp
ftl-lzcc $flags -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage1
```

The compiler chooses its CLI personality from `argv[0]`: `ftl-lzcc` keeps the standalone static default,
while a symlink/copy named `lzcc` (`ln -sf build/stage2 build/lzcc`) selects the GCC/Clang-compatible driver.  

See the [fork guide](fork.md) for the `lzcc`, native-object, runtime-forwarding, and freestanding workflows.

`build/stage1` is a working compiler. The published binary also carries a cache of precompiled runtime code,
recorded by compiling the programs in `src/tools/train`, and is built twice:

```sh
top=$PWD; mkdir -p build/rtmemo && n=0
for f in src/tools/train/*.c src/tools/train/*.cpp; do for o in -O0 -O3; do n=$((n+1)); mkdir -p build/rtmemo/$n
  (cd build/rtmemo && FTLC_RTMEMO_RECORD="$PWD/$n" FTLC_NOCACHE=1 "$top/build/stage1" $o "$top/$f" -o /dev/null); done; done
build/mkembed --rtmemo build/rtmemo build/gen
memo=-DFTLC_RTMEMO_IMAGE=$(sha256sum build/gen/rtmemo.inc | cut -c1-64)
build/stage1 $flags $memo -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage2
build/stage2 $flags $memo -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage3 && cmp build/stage2 build/stage3
```

`build/stage2` is the amd64-linux compiler; stages 2 and 3 are compared to verify the self-hosted build is
reproducible. Without an `ftl-lzcc`, build the first compiler with GCC 14 or later:
`g++ -std=c++23 -O0 -w -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage0` (and `mkembed`, `mkimage` with g++
the same way), then use `build/stage0` for stage 1.

## With xmake

A stock xmake 3.x installation can build and install the compiler from a fresh checkout, without a preinstalled
`lzcc` or `ftl-lzcc`:

```sh
xmake #Optionally specify which architectures to cross-build for.
xmake install -o ~/.local
```

The script performs the staged self-hosted build, records the runtime memo, and checks that stages 2 and 3 are
identical. It reuses an existing `build/xmake/stage2` or `LZCC`/`FTLC` compiler as the bootstrap seed when one
is available; only a fresh checkout without a seed falls back to the host C++ compiler (GCC 14+ or an
equivalent C++23 Clang). Builds also create `build/xmake/lzcc` and its `build/xmake/ftl-lzcc` alias (and both names
under `build/xmake/targets/<triple>/` for cross targets). It builds one compiler with the default plugins
compiled in and installs:

- `bin/<host-triple>-lzcc` and `bin/<host-triple>-ftl-lzcc`;
- convenience links `bin/lzcc` and `bin/ftl-lzcc` when the host target is selected, or when a single non-host target is selected;
- `include/lzcc/compile.h` and `include/lzcc/compile.hpp`;
- for the native-object Linux target (`x86_64-linux-gnu`), `lib/x86_64-linux-gnu/` contains `libftlc.so`, `libftlc.a`, `libftlc.o`, and `libftlc-pic.o`, plus `liblzcc.so`, `liblzcc.a`, and `lzcc-lib.o`;
- on Unix hosts, `share/lzcc/lzccd.{service,plist}` and `bin/lzcc-daemon-setup`.

Every build includes the default plugin set (data: JSON/CSV/TOML, regex, omp, git, interp, layout). `xmake -r` forces a full rebuild and `xmake clean` removes `build/xmake`. Existing builds are skipped when the sources, host compiler, target, and embedded compression setting are unchanged.

### Embedded compression

By default the generated runtime source, prelude source, and pre-lexed library image are stored uncompressed in the
compiler binary. To build a smaller compiler, enable embedded LZ4 compression:

```sh
xmake f --embed-compression=y
xmake
```

For a manual build, pass `--compress-embedded` to both `mkembed` and `mkimage`; `tools/build-release.sh`
automatically builds both the normal and `-compact` variants. Compression reduces the amd64 compiler by roughly
30%, but decompresses about 17 MB at startup, adding roughly 10% to small compile times and ~35 MB to peak RSS.

### Math runtime

The upstream 0.6.3 math implementation is the default. The older pre-0.6.3 implementation remains in the tree
under `src/rt/runtime/legacy-math/` as a rollback and comparison path; select it with:

```sh
xmake f --legacy-math=y
xmake
```

For a manual plugin build, set `FTLC_LEGACY_MATH=1` when running `plugins/build.sh`, or pass
`--runtime-order order-legacy-math.txt` to `mkembed`. See [math 0.6.3 benchmark](math-0.6.3.md) for the x86-64 and arm64 measurements.

### Cross targets with xmake

Select one or more targets with `xmake f --lzcc_targets=<list>`; the default is `host`, and `all` selects
every target. Target names are GCC triples: `x86_64-linux-gnu`, `aarch64-linux-gnu`, `arm64-apple-darwin`,
`x86_64-w64-mingw32`, `wasm32-wasi`, and `wasm64-wasi`. 

For each selected target, `xmake build` builds a compiler that runs on the build host and emits code for that
target. `xmake install -o <prefix>` installs the host target as `bin/<host-triple>-lzcc` plus a
`bin/<host-triple>-ftl-lzcc` link; non-host targets install as `bin/<triple>-ftl-lzcc` (the standalone compiler, which
emits complete target programs/modules without a target linker), and WASI targets follow the same rule. The
selected targets can be installed in one invocation or one at a time into the same prefix:

```sh
xmake f --lzcc_targets=x86_64-linux-gnu,aarch64-linux-gnu,wasm32-wasi
xmake build
xmake install -o ~/.local

# or one target at a time
xmake f --lzcc_targets=aarch64-linux-gnu
xmake build && xmake install -o ~/.local
```

If the host target is selected, plain `bin/lzcc` and `bin/ftl-lzcc` links are installed as well; installing only
one non-host target creates those links pointing to that target's compiler, while installing multiple non-host
targets keeps the triple-prefixed names to avoid ambiguity. Public headers
(`include/lzcc/compile.h`, `compile.hpp`) are installed for every build. Runtime libraries are installed
under `lib/x86_64-linux-gnu/` on the supported native-object target: shared runtime, static runtime archive,
runtime object files, and the host compiler library. Other targets currently have no supported
native-object/shared-runtime backend, so only their compiler and `include/lzcc` headers are installed. Daemon
templates/setup helper are installed with the host target on Unix hosts. Installing one target at a time into
the same prefix adds that target without removing previously installed ones.


## CUDA

CUDA is an optional x86-64 Linux target, selected like any other xmake target with the
`x86_64-linux-gnu-cuda` triple:

```sh
xmake f --lzcc_targets=x86_64-linux-gnu-cuda
xmake build
```

It builds the compiler with `FTLC_CUDA=1` and `src/cuda/`, including its GPU runtime and runtime memory cache.
The result is `build/xmake/targets/x86_64-linux-gnu-cuda/lzcc`; `xmake install` installs it as
`bin/x86_64-linux-gnu-cuda-ftl-lzcc`. Source programs are compiled with the usual CUDA nvcc options (for example
`-arch=sm_70`, `-gencode`, `-Xcompiler`). The CUDA target uses the same fork driver and plugins as other targets;
OpenMP is provided by the `omp` plugin, not by a separate upstream OpenMP runtime.

The manual bootstrap sequence is the standard one with `-DFTLC_CUDA=1 -include src/cuda/core_includes.h`:
build `mkembed`/`mkimage` with that define, run `mkembed src build/gen/cuda`, build `cuda-stage1`, build the two
GPU runtime images with `--cuda-image=0x10000000`/`0x20000000`, run `mkembed --cuda`, build the prebuilt stage1c,
record the runtime memo from `src/tools/train/*` and `src/cuda/train/*.cu`, then build and compare stages 2 and 3.

## Other targets

```sh
defines="-DFTL_ARCH_A64 -DFTL_OS_LINUX"; target=arm64-linux; gen=build/gen/$target
build/mkembed src $gen $target
build/stage2 -std=c++23 -O3 $defines -Isrc -I$gen src/tools/mkimage.cpp -o build/mkimage-$target
build/mkimage-$target $gen/libimage.bin $gen/libimage_embed.cpp
build/stage2 $flags $defines -Isrc -I$gen src/unity.cpp -static -o build/cross-$target   # a cross compiler
mkdir -p build/$target
build/cross-$target $flags $defines -fsigned-char -Isrc -I$gen src/unity.cpp -o build/$target/ftl-lzcc   # runs there
```

On an arm64 machine, build for that target from the start: use the installed `ftl-lzcc` in place of `build/stage2`, and the
last command is not needed: `build/cross-$target` runs there. On arm64 Linux give `-fsigned-char` to every one of these
commands, also to the one that builds `mkembed`; on macOS leave out `-static`.

`-fsigned-char` is needed for a compiler that runs on arm64 Linux. With `target=arm64-macos`
(`-DFTL_ARCH_A64 -DFTL_OS_MACOS`, no `-fsigned-char`) the hosted compiler runs on Apple silicon. The other cross
compilers take `-DFTL_ARCH_X64 -DFTL_OS_WINDOWS` (`amd64-windows`), `-DFTL_ARCH_WASM64 -DFTL_OS_WASI` (`wasm64-wasi`)
and `-DFTL_ARCH_WASM32 -DFTL_OS_WASI` (`wasm32-wasi`).

## Release builds

Releases are published by pushing a `v<version>` tag that matches `src/version.h` (for example `v0.5.3` when
`ftlc_public_version` is `0.5.3`). If the GitHub release was created first through the web UI, run the `release`
workflow manually with that tag to upload the assets to it. The workflow builds every target through
`tools/build-release.sh`:

```sh
bash tools/build-release.sh --stage2 build/stage2 --mkembed build/mkembed --out dist
```

It produces `lzcc-<target>` desktop binaries for `amd64-linux`, `arm64-linux`, `arm64-macos`, and
`amd64-windows.exe`, `ftl-lzcc-amd64-linux-cuda` for CUDA, and `ftl-lzcc-wasm32-wasi.wasm` /
`ftl-lzcc-wasm64-wasi.wasm` for WASI, plus matching `-compact` variants, `latest.txt`, and a generated
`checksums.txt`. All assets include the default plugins. The `-compact` variants compress the embedded runtime
sources and pre-lexed library image. The WASI-hosted binaries are named `ftl-lzcc-*` because the `lzcc` driver is
not available in WebAssembly-hosted builds.
