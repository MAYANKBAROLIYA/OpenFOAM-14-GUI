#!/usr/bin/env bash
set -euo pipefail

usage() {
    echo "Usage: $0 <case-directory> [--check-mesh]" >&2
    echo "Validates Foundation 14 incompressible physics dictionaries; optionally runs checkMesh." >&2
}

if [[ $# -lt 1 || $# -gt 2 ]]; then usage; exit 2; fi
case_directory="$(realpath "$1")"
check_mesh="false"
if [[ $# -eq 2 ]]; then
    [[ "$2" == "--check-mesh" ]] || { usage; exit 2; }
    check_mesh="true"
fi

[[ -d "$case_directory" ]] || { echo "Case directory does not exist: $case_directory" >&2; exit 2; }
[[ -r /opt/openfoam14/etc/bashrc ]] || { echo "OpenFOAM Foundation 14 bashrc is missing." >&2; exit 2; }
# shellcheck disable=SC1091
. /opt/openfoam14/etc/bashrc
[[ "${WM_PROJECT_VERSION:-}" == "14" ]] || {
    echo "Expected OpenFOAM Foundation 14; detected '${WM_PROJECT_VERSION:-unknown}'." >&2
    exit 2
}

required=(
    system/controlDict system/fvSchemes system/fvSolution
    constant/physicalProperties constant/momentumTransport 0/U 0/p
)
for relative in "${required[@]}"; do
    [[ -s "$case_directory/$relative" ]] || {
        echo "Required file is missing or empty: $relative" >&2
        exit 2
    }
done

foam_value() {
    foamDictionary -case "$case_directory" -entry "$2" -value "$1"
}

echo "=== Foundation 14 incompressible physics dictionary validation ==="
solver="$(foam_value system/controlDict solver)"
nu="$(foam_value constant/physicalProperties nu)"
rho="$(foam_value constant/physicalProperties rho)"
simulation_type="$(foam_value constant/momentumTransport simulationType)"
[[ "$solver" == "incompressibleFluid" ]] || { echo "Expected solver=incompressibleFluid, got '$solver'." >&2; exit 1; }
awk -v v="$nu" 'BEGIN { if (v+0 <= 0) exit 1 }' || { echo "Invalid nu value: $nu" >&2; exit 1; }
awk -v v="$rho" 'BEGIN { if (v+0 <= 0) exit 1 }' || { echo "Invalid rho value: $rho" >&2; exit 1; }
[[ "$simulation_type" == "laminar" || "$simulation_type" == "RAS" ]] || {
    echo "Unsupported simulationType: $simulation_type" >&2; exit 1;
}
echo "solver=$solver; simulationType=$simulation_type; rho=$rho; nu=$nu"

# Force a Foundation 14 parse of all required generated dictionaries/fields.
foam_value system/fvSchemes divSchemes >/dev/null
foam_value system/fvSolution solvers >/dev/null
foam_value 0/U dimensions >/dev/null
foam_value 0/p dimensions >/dev/null

if [[ "$simulation_type" == "RAS" ]]; then
    model="$(foam_value constant/momentumTransport RAS.model)"
    turbulence="$(foam_value constant/momentumTransport RAS.turbulence)"
    [[ "$turbulence" == "on" ]] || { echo "RAS turbulence must be on." >&2; exit 1; }
    case "$model" in
        kEpsilon)
            fields=(0/k 0/epsilon 0/nut)
            foam_value system/fvSchemes 'divSchemes.div(phi,k)' >/dev/null
            foam_value system/fvSchemes 'divSchemes.div(phi,epsilon)' >/dev/null
            ;;
        kOmegaSST)
            fields=(0/k 0/omega 0/nut)
            foam_value system/fvSchemes 'divSchemes.div(phi,k)' >/dev/null
            foam_value system/fvSchemes 'divSchemes.div(phi,omega)' >/dev/null
            ;;
        *) echo "Unsupported RAS model: $model" >&2; exit 1 ;;
    esac
    for field in "${fields[@]}"; do
        [[ -s "$case_directory/$field" ]] || { echo "RAS field missing: $field" >&2; exit 1; }
        foam_value "$field" dimensions >/dev/null
    done
    echo "RAS model=$model; turbulence=$turbulence; required fields and schemes parse."
fi

if [[ "$check_mesh" == "true" ]]; then
    [[ -d "$case_directory/constant/polyMesh" ]] || {
        echo "--check-mesh requires an existing constant/polyMesh. Generate/import the mesh first." >&2
        exit 2
    }
    echo "=== Foundation 14 checkMesh ==="
    checkMesh -case "$case_directory" 2>&1 | tee "$case_directory/log.phase6.checkMesh"
fi

echo "Phase 6 dictionary validation passed. No solver run or CFD benchmark was performed."
