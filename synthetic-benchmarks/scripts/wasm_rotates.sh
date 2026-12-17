#!/bin/bash
# Counts the rotate instructions in the wasm binary of nettle-sha256 (static count)
set -euo pipefail
cd "$(dirname "$0")/../wamr/wasm"
trap 'rm -f benchmark.wasm' EXIT

make -s benchmark.wasm BENCHMARK="$PWD/nettle-sha256.c" SCALE_FACTOR="${SCALE_FACTOR:-4}" >&2
"$(clang -print-prog-name=llvm-objdump)" -d benchmark.wasm \
    | { grep -oE 'i(32|64)\.rot[lr]' || true; } | sort | uniq -c
