#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
    echo "Usage: $0 <openfoam-case-directory> <gmsh-mesh-file>" >&2
    exit 2
fi

case_dir="$(realpath "$1")"
mesh_file="$(realpath "$2")"

if [[ ! -d "$case_dir/system" ]]; then
    echo "Not an OpenFOAM case (system/ directory missing): $case_dir" >&2
    exit 2
fi
if [[ ! -f "$mesh_file" ]]; then
    echo "Gmsh mesh not found: $mesh_file" >&2
    exit 2
fi

source /opt/openfoam14/etc/bashrc
if [[ "${WM_PROJECT_VERSION:-}" != "14" ]]; then
    echo "Expected OpenFOAM Foundation 14; detected '${WM_PROJECT_VERSION:-unset}'." >&2
    exit 3
fi
if ! command -v gmshToFoam >/dev/null 2>&1; then
    echo "gmshToFoam is not available in the sourced Foundation 14 environment." >&2
    exit 3
fi

cd "$case_dir"
printf 'Converting Gmsh mesh: %s\nCase directory: %s\n' "$mesh_file" "$case_dir"
gmshToFoam "$mesh_file"
checkMesh
printf '\nGmsh conversion and checkMesh completed. Review the checkMesh output above for warnings.\n'
