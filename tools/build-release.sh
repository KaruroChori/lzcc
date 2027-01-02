#!/usr/bin/env bash
# Build normal and compact release binaries for every supported target, with the default plugins included.
# Usage: tools/build-release.sh [--stage2 PATH] [--mkembed PATH] [--out DIR] [--gen-root DIR]
# Run from any directory in the repository. The stage2 compiler must target amd64-linux.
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
}

runtime_order=()
case "${LEGACY_MATH:-0}" in
    0|""|no|false) ;;
    *) runtime_order=(--runtime-order order-legacy-math.txt) ;;
esac

plugin_runtime=()
collect_plugin_runtime() {
    local dir
    for dir in $(sed -n 's/^#include "\(.*\)\/.*"$/\1/p' plugins/ftlc_plugins.inc | LC_ALL=C sort -u); do
        if [ -f "plugins/$dir/runtime.c" ]; then
            local seen=0 item
            for item in "${plugin_runtime[@]}"; do
                [ "$item" = "plugins/$dir/runtime.c" ] && seen=1
            done
            [ "$seen" = 0 ] && plugin_runtime+=(--plugin-runtime "plugins/$dir/runtime.c")
        fi
    done
}

target_defines() {
    case "$1" in
        amd64-linux|amd64-linux-cuda) echo "-DFTL_ARCH_X64 -DFTL_OS_LINUX" ;;
        arm64-linux) echo "-DFTL_ARCH_A64 -DFTL_OS_LINUX" ;;
        arm64-macos) echo "-DFTL_ARCH_A64 -DFTL_OS_MACOS" ;;
        amd64-windows) echo "-DFTL_ARCH_X64 -DFTL_OS_WINDOWS" ;;
        wasm32-wasi) echo "-DFTL_ARCH_WASM32 -DFTL_OS_WASI" ;;
        wasm64-wasi) echo "-DFTL_ARCH_WASM64 -DFTL_OS_WASI" ;;
        *) echo "build-release: unknown target: $1" >&2; return 1 ;;
    esac
}

target_ext() {
    case "$1" in
        wasm32-wasi|wasm64-wasi) echo ".wasm" ;;
        amd64-windows) echo ".exe" ;;
        *) echo "" ;;
    esac
}

target_prefix() {
    case "$1" in
        wasm32-wasi|wasm64-wasi|amd64-linux-cuda) echo "ftl-lzcc" ;;
        *) echo "lzcc" ;;
    esac
}

hosted_flags() {
    case "$1" in
        arm64-linux) echo "-fsigned-char" ;;
        wasm64-wasi) echo "-Wno-unused-function" ;;
        *) echo "" ;;
    esac
}

prepare_amd64_memo() {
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

targets=(amd64-linux arm64-linux arm64-macos amd64-windows wasm32-wasi wasm64-wasi amd64-linux-cuda)
assets=()

build_cuda_release() {
    local gen="$1" output="$2" suffix="$3"
    local embed_flags=()
    if [ -n "$suffix" ]; then embed_flags=(--compress-embedded); fi
    local tdir="build/release/cuda$suffix"
    mkdir -p "$tdir" "$gen"
    local cuda_flags=(-DFTLC_CUDA=1 -include src/cuda/core_includes.h)
    local defines=(-DFTL_ARCH_X64 -DFTL_OS_LINUX)
    local mkembed_cuda="$tdir/mkembed-cuda"
    local mkimage_cuda="$tdir/mkimage-cuda"
    "$stage2" --driver=ftlc -std=c++23 -O3 "${cuda_flags[@]}" src/tools/mkembed.cpp -o "$mkembed_cuda"
    "$mkembed_cuda" "${embed_flags[@]}" "${plugin_runtime[@]}" "${runtime_order[@]}" src "$gen"
    "$stage2" --driver=ftlc -std=c++23 -O3 "${cuda_flags[@]}" "${defines[@]}" \
        -Isrc -I"$gen" src/tools/mkimage.cpp -o "$mkimage_cuda"
    "$mkimage_cuda" "${embed_flags[@]}" "$gen/libimage.bin" "$gen/libimage_embed.cpp"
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
    local pflags=(-DFTLC_PLUGINS -Iplugins)
    local s2="$tdir/cuda-stage2" s3="$tdir/cuda-stage3"
    "$stage1" "${flags[@]}" "${defines[@]}" "${cuda_flags[@]}" "${memo[@]}" "${pflags[@]}" \
        -Isrc -I"$gen" src/unity.cpp -static -o "$s2"
    "$s2" "${flags[@]}" "${defines[@]}" "${cuda_flags[@]}" "${memo[@]}" "${pflags[@]}" \
        -Isrc -I"$gen" src/unity.cpp -static -o "$s3"
    cmp "$s2" "$s3"
    cp "$s2" "$out/$output"
    chmod +x "$out/$output"
}
ensure_plugin_manifest
collect_plugin_runtime
rm -rf "$out" "$gen_root"
mkdir -p "$out" "$gen_root" build/release

for target in "${targets[@]}"; do
    echo "==> $target"
    if [ "$target" = amd64-linux-cuda ]; then
        for compact in 0 1; do
            suffix=""
            [ "$compact" = 1 ] && suffix="-compact"
            output="ftl-lzcc-$target$suffix"
            build_cuda_release "$gen_root/$target$suffix" "$output" "$suffix"
            test -s "$out/$output"
            assets+=("$output")
            echo "    built $output"
        done
        continue
    fi
    read -r -a defines <<< "$(target_defines "$target")"
    read -r -a hosted <<< "$(hosted_flags "$target")"
    ext=$(target_ext "$target")
    prefix=$(target_prefix "$target")
    cross="build/release/cross-$target"
    for compact in 0 1; do
        suffix=""
        embed_flags=()
        if [ "$compact" = 1 ]; then suffix="-compact"; embed_flags=(--compress-embedded); fi
        output="$prefix-$target$suffix$ext"
        gen="$gen_root/$target$suffix"
        mkdir -p "$gen"

        "$mkembed" "${embed_flags[@]}" "${plugin_runtime[@]}" "${runtime_order[@]}" src "$gen" "$target"
        mkimage="build/release/mkimage-$target$suffix"
        "$stage2" "${flags[@]}" "${defines[@]}" -Isrc -I"$gen" src/tools/mkimage.cpp -o "$mkimage"
        "$mkimage" "${embed_flags[@]}" "$gen/libimage.bin" "$gen/libimage_embed.cpp"

        if [ "$target" = amd64-linux ]; then
            prepare_amd64_memo "$gen"
            "$stage2" "${flags[@]}" "${memo[@]}" "${defines[@]}" -DFTLC_PLUGINS \
                -Iplugins -Isrc -I"$gen" src/unity.cpp -static -o "$out/$output"
            chmod +x "$out/$output"
        else
            if [ ! -x "$cross" ]; then
                "$stage2" "${flags[@]}" "${defines[@]}" -Isrc -I"$gen" src/unity.cpp -static -o "$cross"
            fi
            "$cross" "${flags[@]}" "${hosted[@]}" "${defines[@]}" -DFTLC_PLUGINS \
                -Iplugins -Isrc -I"$gen" src/unity.cpp -o "$out/$output"
        fi
        test -s "$out/$output"
        assets+=("$output")
        echo "    built $output"
    done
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
