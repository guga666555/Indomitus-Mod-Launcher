#!/bin/sh
# Linux offline check: the level rule, then the finders on the exes given as arguments
# (game and server exes must be found, call_to_arms_ed.exe must not).
#   test/run_offline_check.sh [call_to_arms.exe call_to_arms_server.exe call_to_arms_ed.exe]
set -e
cd "$(dirname "$0")/.."
mkdir -p dist
gcc -std=gnu11 -O1 -Wall -Wextra -DHS_TEST -Wno-unused-function -o dist/hs_test_linux src/gem_hiveswarm.c
./dist/hs_test_linux
for exe in "$@"; do
    case "$exe" in
        *_ed.exe) ./dist/hs_test_linux "$exe" none ;;
        *)        ./dist/hs_test_linux "$exe" ;;
    esac
done
