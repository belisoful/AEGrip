#!/bin/sh
# Merges the clang profiles of a coverage build's test run, prints the line coverage of include/ and
# src/, and fails below the minimum.
#
#   scripts/coverage.sh build/coverage [minimum-percent]
set -eu

build="${1:?usage: coverage.sh <build-dir> [minimum]}"
minimum="${2:-85}"
root="$(cd "$(dirname "$0")/.." && pwd)"
program="$build/tests/aegrip_core_tests"
second="$build/tests/aegrip_ae_tests"
third="$build/tests/aegrip_kernel_tests"
# Built only with the After Effects SDK.
fourth="$build/tests/aegrip_bridge_tests"
if [ ! -f "$fourth" ]; then
	fourth="$third"
fi

# A profile older than the program belongs to an earlier build.
profiles="$(find "$build/profiles" -name '*.profraw' -newer "$program" 2>/dev/null || true)"
if [ -z "$profiles" ]; then
	echo "no current profile under $build/profiles; run ctest --preset coverage first" >&2
	exit 1
fi
llvm_profdata="$(xcrun -f llvm-profdata 2>/dev/null || command -v llvm-profdata)"
llvm_cov="$(xcrun -f llvm-cov 2>/dev/null || command -v llvm-cov)"
# shellcheck disable=SC2086
"$llvm_profdata" merge -sparse $profiles -o "$build/coverage.profdata"
"$llvm_cov" report "$program" -object "$second" -object "$third" -object "$fourth" -instr-profile="$build/coverage.profdata" "$root/src" "$root/include"
lines="$("$llvm_cov" export "$program" -object "$second" -object "$third" -object "$fourth" -instr-profile="$build/coverage.profdata" -summary-only "$root/src" "$root/include" |
	python3 -c 'import json, sys; print(json.load(sys.stdin)["data"][0]["totals"]["lines"]["percent"])')"
echo "line coverage: ${lines}% (minimum ${minimum}%)"
awk -v have="$lines" -v need="$minimum" 'BEGIN { exit (have + 0 >= need + 0) ? 0 : 1 }'
