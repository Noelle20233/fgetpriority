#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
CC=${CC:-gcc}
CXX=${CXX:-g++}
OUT=${OUT:-/tmp/fgp-tests}
mkdir -p "$OUT"

$CC -std=gnu11 -O2 -Wall -Wextra -Werror -I"$ROOT/include" \
	"$ROOT/tests/test_match.c" -o "$OUT/test_match"
$CC -std=gnu11 -O2 -Wall -Wextra -Werror -I"$ROOT/include" \
	-I"$ROOT/tools/fgpctl" "$ROOT/tests/test_parse.c" \
	"$ROOT/tools/fgpctl/parse.c" -o "$OUT/test_parse"
$CC -std=gnu11 -O2 -Wall -Wextra -Werror -I"$ROOT/include" \
	"$ROOT/tests/test_abi.c" -o "$OUT/test_abi"
$CXX -std=c++17 -O2 -Wall -Wextra -Werror \
	"$ROOT/tools/hma-sync/main.cpp" -o "$OUT/fgp-hma"

"$OUT/test_match"
"$OUT/test_parse"
"$OUT/test_abi"
sh "$ROOT/tests/test_hma.sh" "$OUT/fgp-hma"