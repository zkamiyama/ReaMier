#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=$(realpath "${1:?pass a clean MLT checkout}")
test "$(git -C "$src" rev-parse HEAD)" = "$(cat "$root/mlt/upstream.sha")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git -C "$src" archive HEAD | tar -x -C "$work"
cd "$work"
git apply --check "$root/mlt/precision.patch"
git apply "$root/mlt/precision.patch"
options=()
while read -r mod; do
    if [[ $mod != MOD_PLACEBO ]]; then options+=("-D$mod=OFF"); fi
done < <(sed -nE 's/^option\((MOD_[A-Z0-9_]+) .*/\1/p' CMakeLists.txt)
cmake -S . -B build -G Ninja -DMOD_PLACEBO=ON -DBUILD_TESTING=OFF "${options[@]}"
cmake --build build --parallel 3 --target mltplacebo
lib=$(dirname "$(find build -name libmlt-7.so -print -quit)")
test -f "$lib/libmlt-7.so"
export_header=$(find build -name mlt_export.h -print -quit)
test -n "$export_header"
cc -std=gnu11 -I"$(dirname "$export_header")" -Isrc -Ibuild/src -Ibuild/src/framework -Isrc/framework -Ibuild -Isrc/modules/placebo "$root/tests/mlt/precision.c" src/modules/placebo/color_space.c \
    -L"$lib" -Wl,-rpath,"$lib" -lmlt-7 $(pkg-config --cflags --libs libplacebo) -o precision
./precision
