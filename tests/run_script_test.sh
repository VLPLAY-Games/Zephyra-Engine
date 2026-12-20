#!/bin/sh
# Runs one graph through the interpreter and through generated C; both must print the same RESULT.
# usage: tests/run_script_test.sh <path to libzephyra.a> [work dir]
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
LIB=${1:?path to libzephyra.a}
WORK=${2:-$(mktemp -d)}
mkdir -p "$WORK" && cd "$WORK"
INC="-I$ROOT/engine/include -I$ROOT/tests"
LIBS="$LIB -lX11 -lGL -lm -lstdc++"
${CC:-cc} ${CFLAGS:-} -std=gnu11 -Wall $INC "$ROOT/tests/script_test.c" $LIBS ${LDFLAGS:-} -o script_test
./script_test gen.c kitchen.c | tee interp.txt
${CC:-cc} ${CFLAGS:-} -std=gnu11 -Wall -Werror $INC -c kitchen.c -o kitchen.o && echo "script: kitchen-sink generated C compiles (all node types)"
${CC:-cc} ${CFLAGS:-} -std=gnu11 -Wall $INC "$ROOT/tests/script_compiled.c" gen.c $LIBS ${LDFLAGS:-} -o script_compiled
./script_compiled | tee comp.txt
[ "$(grep -o 'RESULT.*' interp.txt)" = "$(grep -o 'RESULT.*' comp.txt)" ] && echo "script: interpreter and generated C agree"
