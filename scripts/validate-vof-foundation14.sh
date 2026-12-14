#!/usr/bin/env bash
# Run this inside the user's Foundation 14 environment after converting the
# generated Gmsh mesh and checking it with checkMesh.
set -Eeuo pipefail

usage() {
    cat <<'USAGE'
Usage:
  ./scripts/validate-vof-foundation14.sh <case-directory>

Optional:
  CFDW_OPENFOAM_BASHRC=/path/to/openfoam14/etc/bashrc

The script verifies the Foundation release and native solver selection, runs
checkMesh and foamRun, then checks for saved alpha.<phase> fields and the
Foundation 14 alpha-bound / phase-volume diagnostic outputs.
USAGE
}

if [[ $# -ne 1 || "$1" == "-h" || "$1" == "--help" ]]; then
    usage
    exit $(( $# == 1 ? 0 : 2 ))
fi

case_dir=$(cd "$1" && pwd -P)
if [[ -n "${CFDW_OPENFOAM_BASHRC:-}" ]]; then
    if [[ ! -r "$CFDW_OPENFOAM_BASHRC" ]]; then
        echo "ERROR: CFDW_OPENFOAM_BASHRC is not readable: $CFDW_OPENFOAM_BASHRC" >&2
        exit 2
    fi
    # shellcheck disable=SC1090
    source "$CFDW_OPENFOAM_BASHRC"
fi

for utility in foamVersion foamDictionary checkMesh foamRun; do
    command -v "$utility" >/dev/null 2>&1 || {
        echo "ERROR: $utility is unavailable. Source the OpenFOAM Foundation 14 bashrc first." >&2
        exit 2
    }
done

version_output=$(foamVersion 2>&1 || true)
printf 'OpenFOAM environment: %s\n' "$version_output"
if [[ "$version_output" != *"14"* ]]; then
    echo "ERROR: this case targets OpenFOAM Foundation 14; detected version does not identify release 14." >&2
    exit 2
fi

for required in \
    system/controlDict system/fvSchemes system/fvSolution \
    system/cfdworkbenchVofDiagnostics system/cfdw-vof.properties \
    constant/phaseProperties constant/g 0/U 0/p_rgh; do
    [[ -s "$case_dir/$required" ]] || {
        echo "ERROR: required VOF case file is missing or empty: $required" >&2
        exit 3
    }
done

solver=$(foamDictionary "$case_dir/system/controlDict" -entry solver -value 2>&1 | tail -n1 | tr -d '\r')
if [[ "$solver" != "incompressibleVoF" ]]; then
    echo "ERROR: expected system/controlDict solver=incompressibleVoF; got '$solver'." >&2
    exit 3
fi

phase=$(awk -F= '$1 == "phase1" { print $2; exit }' "$case_dir/system/cfdw-vof.properties")
[[ -n "$phase" ]] || { echo "ERROR: cannot determine alpha phase name from system/cfdw-vof.properties." >&2; exit 3; }
alpha_field="alpha.$phase"
[[ -s "$case_dir/0/$alpha_field" ]] || { echo "ERROR: missing initial field 0/$alpha_field." >&2; exit 3; }

# Require adaptive time stepping and maxAlphaCo on the generated VOF path.
adjust=$(foamDictionary "$case_dir/system/controlDict" -entry adjustTimeStep -value 2>&1 | tail -n1 | tr -d '\r')
[[ "$adjust" == "yes" || "$adjust" == "true" ]] || {
    echo "ERROR: VOF controlDict must enable adjustTimeStep." >&2
    exit 3
}
if ! grep -Eq '(^|[[:space:]])maxAlphaCo[[:space:]]+[0-9.eE+-]+;' "$case_dir/system/controlDict"; then
    echo "ERROR: controlDict is missing maxAlphaCo." >&2
    exit 3
fi

printf '\n[1/2] Running Foundation 14 checkMesh...\n'
check_log="$case_dir/log.checkMesh.vof-validation"
if ! checkMesh -case "$case_dir" -allTopology -allGeometry 2>&1 | tee "$check_log"; then
    echo "ERROR: checkMesh failed. Inspect $check_log" >&2
    exit 4
fi
if ! grep -Eqi 'Mesh OK|Mesh OK\.' "$check_log"; then
    echo "ERROR: checkMesh did not report an explicit Mesh OK result. Inspect $check_log" >&2
    exit 4
fi

printf '\n[2/2] Running Foundation 14 foamRun (solver module: incompressibleVoF)...\n'
run_log="$case_dir/log.foamRun.vof-validation"
if ! (cd "$case_dir" && foamRun 2>&1) | tee "$run_log"; then
    echo "ERROR: foamRun failed. Inspect $run_log" >&2
    exit 5
fi
if grep -Eqi 'FOAM FATAL|FOAM ABORT' "$run_log"; then
    echo "ERROR: OpenFOAM reported a fatal error. Inspect $run_log" >&2
    exit 5
fi

# Find the latest numeric time directory without assuming a fixed time format.
latest_time_dir=$(find "$case_dir" -mindepth 1 -maxdepth 1 -type d -printf '%f\n' \
    | awk '/^[0-9]+([.][0-9]+)?$/ { print }' | sort -V | tail -n1)
if [[ -z "$latest_time_dir" || ! -s "$case_dir/$latest_time_dir/$alpha_field" ]]; then
    echo "ERROR: foamRun did not leave a readable $alpha_field field in a numeric time directory." >&2
    exit 6
fi

bounds_dir="$case_dir/postProcessing/alphaBounds"
volume_dir="$case_dir/postProcessing/alphaVolume"
if [[ ! -d "$bounds_dir" || -z "$(find "$bounds_dir" -type f -name '*.dat' -print -quit 2>/dev/null)" ]]; then
    echo "ERROR: alphaBounds function-object output is missing. Check the Foundation 14 function-object log in $run_log." >&2
    exit 6
fi
if [[ ! -d "$volume_dir" || -z "$(find "$volume_dir" -type f -name '*.dat' -print -quit 2>/dev/null)" ]]; then
    echo "ERROR: alphaVolume function-object output is missing. Check the Foundation 14 function-object log in $run_log." >&2
    exit 6
fi

cat <<SUMMARY

Foundation 14 VOF runtime checks completed successfully.
  Case:              $case_dir
  Solver module:     $solver
  Alpha field:       $alpha_field
  Latest saved time: $latest_time_dir
  Mesh log:          $check_log
  Solver log:        $run_log
  Alpha extrema:     $bounds_dir
  Phase volume:      $volume_dir

Review the alphaBounds minimum/maximum values against [0,1] (allowing only
small round-off tolerance). For a closed, impermeable domain, compare the
alphaVolume volIntegrate(alpha) values over time to assess phase-volume
conservation. For an open domain, account for the net phase flux through
boundaries before judging conservation. This script confirms execution and
diagnostic production; it does not automatically certify a case-specific
conservation tolerance or compare a dam-break solution to an analytical
reference.
SUMMARY
