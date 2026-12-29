#!/bin/sh
# GEM Teleport offline check on Linux (tests/run_offline_check.py is the Windows twin): builds the TP_TEST exe natively with zig cc
# (python3 -m ziglang cc works too) and runs it on the exes given, then builds the dll with -Werror into out/.
# (a PIE on Linux loads far from the exes' 0x140000000 image base, so no --image-base is needed here)
# usage: sh tests/run_offline_check.sh <call_to_arms.exe> <call_to_arms_ed.exe> <call_to_arms_server.exe>
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
ZIG=${ZIG:-"python3 -m ziglang"}
WARN="-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers"
mkdir -p "$HERE/out"
$ZIG cc -O1 -DTP_TEST $WARN -Wno-unused-function -Wno-unused-variable -include "$HERE/tests/linux_compat.h" -o "$HERE/out/tp_test" "$HERE/src/gem_teleport.c" -lm
bad=0
for exe in "$@"; do "$HERE/out/tp_test" "$exe" || bad=1; done
$ZIG cc -target x86_64-windows-gnu -O2 -s -shared $WARN -Werror -o "$HERE/out/werror_check.dll" "$HERE/src/gem_teleport.c" -lkernel32 -luser32 -lm
if [ $bad = 0 ]; then echo "OFFLINE CHECK OK"; else echo "OFFLINE CHECK FAILED"; exit 1; fi
