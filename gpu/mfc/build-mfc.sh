#!/bin/bash
# Build iOS arm64 (ARMv8.0, 0-LSE) mfc-test binary and libheromfc.dylib VideoToolbox plugin.
#   build-mfc.sh [OUT_DIR]
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-"$HERE/out"}
mkdir -p "$OUT"

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
CC="xcrun --sdk iphoneos clang -arch arm64 -mcpu=cortex-a53 -mno-outline-atomics -miphoneos-version-min=16.0 -isysroot $SDK"

$CC -O2 -Wall -Wextra -Werror -I"$HERE" -o "$OUT/mfc-test" "$HERE/mfc_test.c"
codesign -s - -f "$OUT/mfc-test"

$CC -O2 -Wall -Wextra -Werror -dynamiclib -I"$HERE" \
  -o "$OUT/libheromfc.dylib" "$HERE/libheromfc.c" \
  -install_name @rpath/libheromfc.dylib \
  -framework CoreFoundation -framework CoreMedia -framework CoreVideo
codesign -s - -f "$OUT/libheromfc.dylib"

for f in "$OUT/mfc-test" "$OUT/libheromfc.dylib"; do
  HITS=$(xcrun llvm-objdump -d --no-show-raw-insn "$f" | grep -E '\s(cas|casp|ldadd|ldclr|ldeor|ldset|ldsmax|ldsmin|ldumax|ldumin|stadd|stclr|steor|stset|stsmax|stsmin|stumax|stumin|swp)[a-z]*\s' || true)
  if [ -n "$HITS" ]; then
    echo "ERROR: LSE instructions found in $f" >&2
    exit 1
  fi
  echo "OK (0-LSE): $f ($(stat -f%z "$f") bytes)"
done
