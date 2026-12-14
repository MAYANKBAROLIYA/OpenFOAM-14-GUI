#!/usr/bin/env bash
set -euo pipefail

usage() {
    echo "Usage: $0 <case-directory> [--run]" >&2
    echo "Runs Foundation 14 foamDictionary checks, blockMesh and checkMesh." >&2
    echo "Pass --run to additionally execute foamRun to the case's configured endTime." >&2
}

if [[ $# -lt 1 || $# -gt 2 ]]; then usage; exit 2; fi
case_directory="$(realpath "$1")"
run_solver="false"
if [[ $# -eq 2 ]]; then
    [[ "$2" == "--run" ]] || { usage; exit 2; }
    run_solver="true"
fi

if [[ ! -d "$case_directory" ]]; then
    echo "Case directory does not exist: $case_directory" >&2
    exit 2
fi
if [[ ! -r /opt/openfoam14/etc/bashrc ]]; then
    echo "OpenFOAM Foundation 14 bashrc is missing: /opt/openfoam14/etc/bashrc" >&2
    exit 2
fi
# shellcheck disable=SC1091
. /opt/openfoam14/etc/bashrc
if [[ "${WM_PROJECT_VERSION:-}" != "14" ]]; then
    echo "Expected OpenFOAM Foundation 14; detected '${WM_PROJECT_VERSION:-unknown}'." >&2
    exit 2
fi

for required in system/controlDict system/fvSchemes system/fvSolution \
                system/blockMeshDict constant/physicalProperties \
                constant/momentumTransport 0/U 0/p; do
    [[ -s "$case_directory/$required" ]] || {
        echo "Required case file is missing or empty: $required" >&2
        exit 2
    }
done

echo "=== Foundation 14 dictionary checks ==="
solver="$(foamDictionary -case "$case_directory" -entry solver -value system/controlDict)"
model="$(foamDictionary -case "$case_directory" -entry simulationType -value constant/momentumTransport)"
viscosity="$(foamDictionary -case "$case_directory" -entry nu -value constant/physicalProperties)"
[[ "$solver" == "incompressibleFluid" ]] || { echo "Unexpected solver module: $solver" >&2; exit 1; }
[[ "$model" == "laminar" ]] || { echo "Unexpected momentum transport model: $model" >&2; exit 1; }
awk -v value="$viscosity" 'BEGIN { if (value+0 <= 0) exit 1 }' || {
    echo "Invalid kinematic viscosity returned by foamDictionary: $viscosity" >&2; exit 1;
}
echo "solver=$solver, simulationType=$model, nu=$viscosity"

echo "=== blockMesh ==="
blockMesh -case "$case_directory" 2>&1 | tee "$case_directory/log.blockMesh"

echo "=== checkMesh ==="
checkMesh -case "$case_directory" 2>&1 | tee "$case_directory/log.checkMesh"

echo "=== Mesh and dictionary validation passed ==="

if [[ "$run_solver" == "true" ]]; then
    echo "=== foamRun (runs to configured endTime) ==="
    foamRun -case "$case_directory" 2>&1 | tee "$case_directory/log.foamRun"
    echo "=== foamRun completed ==="
fi
