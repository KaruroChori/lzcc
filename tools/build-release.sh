#!/usr/bin/env bash
# Build release binaries for every supported target, including plugin variants.
# Usage: tools/build-release.sh [--stage2 PATH] [--mkembed PATH] [--out DIR] [--gen-root DIR]
# Run from any directory in the repository. The stage2 compiler must target x64-linux.
set -euo pipefail

stage2="build/stage2"
mkembed="build/mkembed"
out="dist"
gen_root="build/release-gen"

while [ $# -gt 0 ]; do
    case "$1" in
        --stage2) stage2=${2:?}; shift 2 ;;
        --mkembed) mkembed=${2:?}; shift 2 ;;
        --out) out=${2:?}; shift 2 ;;
        --gen-root) gen_root=${2:?}; shift 2 ;;
        -h|--help) sed -n '2,4p' "$0"; exit 0 ;;
        *) echo "build-release: unknown argument: $1" >&2; exit 2 ;;
    esac
done

cd "$(dirname "$0")/.."
top_abs=$PWD
test -x "$stage2" || { echo "build-release: stage2 compiler not executable: $stage2" >&2; exit 2; }
test -x "$mkembed" || { echo "build-release: mkembed not executable: $mkembed" >&2; exit 2; }

flags=(-std=c++23 -O3 -Wall -Wextra -Wno-unused-parameter)
memo=()
if [ -n "${MEMO:-}" ]; then
    read -r -a memo <<< "$MEMO"
fi

ensure_plugin_manifest() {
    if [ ! -f plugins/ftlc_plugins.inc ]; then
        cat > plugins/ftlc_plugins.inc <<'EOF'
#include "data/json.cpp"
#include "data/csv.cpp"
#include "data/toml.cpp"
#include "regex/re.cpp"
#include "layout/layout.cpp"
#include "omp/omp.cpp"
#include "git/git.cpp"
#include "interp/interp.cpp"
EOF
    fi
}

target_defines() {
    case "$1" in
        x64-linux|x64-linux-cuda) echo "-DFTL_ARCH_X64 -DFTL_OS_LINUX" ;;
        a64-linux) echo "-DFTL_ARCH_A64 -DFTL_OS_LINUX" ;;
        a64-macos) echo "-DFTL_ARCH_A64 -DFTL_OS_MACOS" ;;
        x64-windows) echo "-DFTL_ARCH_X64 -DFTL_OS_WINDOWS" ;;
        wasm32-wasi) echo "-DFTL_ARCH_WASM32 -DFTL_OS_WASI" ;;
        wasm64-wasi) echo "-DFTL_ARCH_WASM64 -DFTL_OS_WASI" ;;
        *) echo "build-release: unknown target: $1" >&2; return 1 ;;
    esac
}

target_ext() {
    case "$1" in
        wasm32-wasi|wasm64-wasi) echo ".wasm" ;;
        x64-windows) echo ".exe" ;;
        *) echo "" ;;
    esac
}

target_prefix() {
    case "$1" in
        wasm32-wasi|wasm64-wasi|x64-linux-cuda) echo "ftl-lzcc" ;;
        *) echo "lzcc" ;;
    esac
}

hosted_flags() {
    case "$1" in
        a64-linux) echo "-fsigned-char" ;;
        wasm64-wasi) echo "-Wno-unused-function" ;;
        *) echo "" ;;
    esac
}

prepare_x64_memo() {
    local gen_dir=$1
    [ ${#memo[@]} -gt 0 ] || return 0
    [ -f "$gen_dir/rtmemo.inc" ] && return 0
    for candidate in build/gen/rtmemo.inc build/xmake/gen/rtmemo.inc "$(dirname "$stage2")/gen/rtmemo.inc"; do
        if [ -f "$candidate" ]; then
            cp "$candidate" "$gen_dir/rtmemo.inc"
            return 0
        fi
    done
    echo "build-release: warning: MEMO is set but rtmemo.inc was not found; building without the runtime memo" >&2
    memo=()
}

targets=(x64-linux a64-linux a64-macos x64-windows wasm32-wasi wasm64-wasi x64-linux-cuda)
assets=()

build_cuda_release() {
    local gen="$1" normal="$2" plugins="$3"
    local tdir=build/release/cuda
    mkdir -p "$tdir" "$gen"
    local cuda_flags=(-DFTLC_CUDA=1 -include src/cuda/core_includes.h)
    local defines=(-DFTL_ARCH_X64 -DFTL_OS_LINUX)
    local mkembed_cuda="$tdir/mkembed-cuda"
    local mkimage_cuda="$tdir/mkimage-cuda"
    "$stage2" --driver=ftlc -std=c++23 -O3 "${cuda_flags[@]}" src/tools/mkembed.cpp -o "$mkembed_cuda"
    "$mkembed_cuda" src "$gen"
    "$stage2" --driver=ftlc -std=c++23 -O3 "${cuda_flags[@]}" "${defines[@]}" \
        -Isrc -I"$gen" src/tools/mkimage.cpp -o "$mkimage_cuda"
    "$mkimage_cuda" "$gen/libimage.bin" "$gen/libimage_embed.cpp"
    local stage1="$tdir/cuda-stage1"
    "$stage2" --driver=ftlc "${flags[@]}" "${defines[@]}" "${cuda_flags[@]}" \
        -Isrc -I"$gen" src/unity.cpp -static -o "$stage1"
    local img1="$tdir/cuda-0x10000000" img2="$tdir/cuda-0x20000000"
    "$stage1" -std=c++23 -O3 -Isrc/cuda/rt/include -I"$gen" --cuda-image=0x10000000 src/cuda/rt/image.cpp -o "$img1"
    "$stage1" -std=c++23 -O3 -Isrc/cuda/rt/include -I"$gen" --cuda-image=0x20000000 src/cuda/rt/image.cpp -o "$img2"
    "$mkembed_cuda" --cuda "$img1" "$img2" "$gen"
    local stage1c="$tdir/cuda-stage1c"
    "$stage1" "${flags[@]}" "${defines[@]}" "${cuda_flags[@]}" -DFTLC_CUDA_PREBUILT \
        -Isrc -I"$gen" src/unity.cpp -static -o "$stage1c"
    local rtmemo="$tdir/rtmemo-cuda"
    rm -rf "$rtmemo"
    mkdir -p "$rtmemo"
    local n=0
    local files=()
    while IFS= read -r filepath; do files+=("$filepath"); done < <(
        for pattern in src/tools/train/*.c src/tools/train/*.cpp src/cuda/train/*.cu; do
            for filepath in $pattern; do [ -f "$filepath" ] && printf '%s\n' "$filepath"; done
        done | LC_ALL=C sort
    )
    for filepath in "${files[@]}"; do
        for opt in -O0 -O3; do
            n=$((n + 1))
            mkdir -p "$rtmemo/$n"
            (cd "$rtmemo" && FTLC_RTMEMO_RECORD="$PWD/$n" FTLC_NOCACHE=1 "$top_abs/$stage1c" $opt "$top_abs/$filepath" -o /dev/null)
        done
    done
    "$mkembed_cuda" --rtmemo "$rtmemo" "$gen"
    local memohash
    memohash=$(sha256sum "$gen/rtmemo.inc" | cut -c1-64)
    local memo=(-DFTLC_CUDA_PREBUILT "-DFTLC_RTMEMO_IMAGE=$memohash")
    for variant in normal plugins; do
        local target_out="$normal" pflags=()
        if [ "$variant" = plugins ]; then
            target_out="$plugins"
            pflags=(-DFTLC_PLUGINS -Iplugins)
        fi
        local s2="$tdir/cuda-stage2-$variant" s3="$tdir/cuda-stage3-$variant"
        "$stage1" "${flags[@]}" "${defines[@]}" "${cuda_flags[@]}" "${memo[@]}" "${pflags[@]}" \
            -Isrc -I"$gen" src/unity.cpp -static -o "$s2"
        "$s2" "${flags[@]}" "${defines[@]}" "${cuda_flags[@]}" "${memo[@]}" "${pflags[@]}" \
            -Isrc -I"$gen" src/unity.cpp -static -o "$s3"
        cmp "$s2" "$s3"
        cp "$s2" "$out/$target_out"
        chmod +x "$out/$target_out"
    done
}
ensure_plugin_manifest
rm -rf "$out" "$gen_root"
mkdir -p "$out" "$gen_root" build/release

for target in "${targets[@]}"; do
    echo "==> $target"
    if [ "$target" = x64-linux-cuda ]; then
        normal="ftl-lzcc-$target"
        plugins="$normal-plugins"
        build_cuda_release "$gen_root/$target" "$normal" "$plugins"
        test -s "$out/$normal"
        test -s "$out/$plugins"
        assets+=("$normal" "$plugins")
        echo "    built $normal and $plugins"
        continue
    fi
    read -r -a defines <<< "$(target_defines "$target")"
    read -r -a hosted <<< "$(hosted_flags "$target")"
    ext=$(target_ext "$target")
    prefix=$(target_prefix "$target")
    normal="$prefix-$target$ext"
    plugins="$prefix-$target-plugins$ext"
    gen="$gen_root/$target"
    mkdir -p "$gen"

    "$mkembed" src "$gen" "$target"
    mkimage="build/release/mkimage-$target"
    "$stage2" "${flags[@]}" "${defines[@]}" -Isrc -I"$gen" src/tools/mkimage.cpp -o "$mkimage"
    "$mkimage" "$gen/libimage.bin" "$gen/libimage_embed.cpp"

    if [ "$target" = x64-linux ]; then
        cp "$stage2" "$out/$normal"
        chmod +x "$out/$normal"
        prepare_x64_memo "$gen"
        "$stage2" "${flags[@]}" "${memo[@]}" "${defines[@]}" -DFTLC_PLUGINS \
            -Iplugins -Isrc -I"$gen" src/unity.cpp -static -o "$out/$plugins"
    else
        cross="build/release/cross-$target"
        "$stage2" "${flags[@]}" "${defines[@]}" -Isrc -I"$gen" src/unity.cpp -static -o "$cross"
        "$cross" "${flags[@]}" "${hosted[@]}" "${defines[@]}" -Isrc -I"$gen" src/unity.cpp -o "$out/$normal"
        "$cross" "${flags[@]}" "${hosted[@]}" "${defines[@]}" -DFTLC_PLUGINS \
            -Iplugins -Isrc -I"$gen" src/unity.cpp -o "$out/$plugins"
    fi

    test -s "$out/$normal"
    test -s "$out/$plugins"
    assets+=("$normal" "$plugins")
    echo "    built $normal and $plugins"
done

version=$(sed -n 's/.*ftlc_public_version = "\([^"]*\)".*/\1/p' src/version.h)
test -n "$version"
printf '%s\n' "$version" > "$out/latest.txt"
(
    cd "$out"
    printf '%s\n' "${assets[@]}" | LC_ALL=C sort | xargs sha256sum > checksums.txt
    sha256sum -c checksums.txt >/dev/null
)

echo "release assets in $out"
ls -lh "$out"
