#!/usr/bin/env bash
set -euo pipefail
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
cd -- "$repo_root"
jobs="${CFDWORKBENCH_BUILD_JOBS:-4}"
test_jobs="${CFDWORKBENCH_TEST_JOBS:-2}"

run_configuration() {
  local preset=$1 build_dir="$repo_root/build/$1"
  echo "=== M10 configure: $preset ==="
  cmake --preset "$preset"
  echo "=== M10 build: $preset ==="
  cmake --build --preset "$preset" --parallel "$jobs"
  echo "=== M10 regression batch 1: inherited + benchmark contracts ($preset) ==="
  ctest --test-dir "$build_dir" --output-on-failure --parallel "$test_jobs" \
    -E '^milestone10_runner_mock_integration$'
  echo "=== M10 regression batch 2: staged runner integration ($preset) ==="
  python3 tests/milestone10_runner_mock_integration_test.py
}

run_configuration linux-core-validation
run_configuration linux-core-release

echo
echo "=== M10 source-case preflight ==="
python3 scripts/validate_milestone10.py preflight --include-cylinder \
  --json /tmp/cfdworkbench-m10-source-preflight.json

echo "=== M10 script and Python syntax checks ==="
bash -n scripts/run-milestone10-foundation14.sh scripts/run-milestone10-dfg-cylinder.sh
python3 -m py_compile scripts/validate_milestone10.py scripts/foam_sets_to_csv.py \
  scripts/compare_ghia_cavity.py scripts/compare_rectangular_duct.py \
  scripts/compare_dfg_cylinder.py tests/milestone10_benchmark_harness_test.py \
  tests/milestone10_runner_mock_integration_test.py

git diff --check

echo
echo "M10 portable Debug/Release builds, split regression batches, benchmark source preflight and script checks passed."
echo "Real CFD still requires Ubuntu-24.04 + OpenFOAM Foundation 14; use scripts/run-milestone10-foundation14.sh."
echo "Optional DFG Re=20 cylinder additionally requires WSL Gmsh and gmshToFoam."
