#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
CC=${CC:-gcc}
OUT=${OUT:-/tmp/fgp-tests}
mkdir -p "$OUT"

$CC -std=gnu11 -O2 -Wall -Wextra -Werror -I"$ROOT/include" \
	"$ROOT/tests/test_match.c" -o "$OUT/test_match"
$CC -std=gnu11 -O2 -Wall -Wextra -Werror -I"$ROOT/include" \
	-I"$ROOT/tools/fgpctl" "$ROOT/tests/test_parse.c" \
	"$ROOT/tools/fgpctl/parse.c" -o "$OUT/test_parse"
$CC -std=gnu11 -O2 -Wall -Wextra -Werror -I"$ROOT/include" \
	"$ROOT/tests/test_abi.c" -o "$OUT/test_abi"

"$OUT/test_match"
"$OUT/test_parse"
"$OUT/test_abi"