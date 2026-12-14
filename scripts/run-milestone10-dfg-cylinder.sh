#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
case_source="$repo_root/benchmarks/M10/2D/DFGCylinderRe20"
output_base="${1:-$repo_root/validation-results/M10}"
mkdir -p -- "$output_base"
output_base="$(cd -- "$output_base" && pwd -P)"
run_root="$output_base/dfg-cylinder-$(date -u +%Y%m%dT%H%M%SZ)-$$"
work="$(mktemp -d /tmp/cfdw-m10-dfg-re20.XXXXXX)"

cleanup() { rm -rf -- "$work"; }
trap cleanup EXIT

if [[ -r /opt/openfoam14/etc/bashrc ]]; then
  # shellcheck disable=SC1091
  . /opt/openfoam14/etc/bashrc
fi
if [[ "${WM_PROJECT_VERSION:-}" != "14" ]]; then
  echo "ERROR: OpenFOAM Foundation 14 is required; detected '${WM_PROJECT_VERSION:-unknown}'." >&2
  exit 69
fi
for tool in gmsh gmshToFoam foamDictionary checkMesh foamRun foamPostProcess python3; do
  command -v "$tool" >/dev/null 2>&1 || { echo "ERROR: required command not found: $tool" >&2; exit 69; }
done

cp -a -- "$case_source/." "$work/"
cd -- "$work"
mkdir -p -- "$run_root"

{
  echo "[1/5] Gmsh 3D extrusion and ASCII MSH 2.2 export"
  gmsh -3 geometry/dfg_cylinder_re20.geo -format msh2 -setnumber Mesh.Binary 0 -o geometry/dfg_cylinder_re20.msh
  [[ -s geometry/dfg_cylinder_re20.msh ]] || { echo "Gmsh output is missing." >&2; exit 1; }
  mesh_version="$(awk '/^\$MeshFormat$/{getline; print $1; exit}' geometry/dfg_cylinder_re20.msh)"
  mesh_binary="$(awk '/^\$MeshFormat$/{getline; print $2; exit}' geometry/dfg_cylinder_re20.msh)"
  [[ "$mesh_version" == "2.2" && "$mesh_binary" == "0" ]] || {
    echo "Expected ASCII MSH 2.2; detected version=$mesh_version binary=$mesh_binary." >&2; exit 1;
  }
  grep -q '^\$PhysicalNames$' geometry/dfg_cylinder_re20.msh || {
    echo "Gmsh mesh has no PhysicalNames; refusing to lose boundary groups." >&2; exit 1;
  }
  while IFS=$'\t' read -r patch_name poly_type engineering_type; do
    [[ -z "$patch_name" || "$patch_name" == \#* ]] && continue
    grep -Fq "\"${patch_name}\"" geometry/dfg_cylinder_re20.msh || {
      echo "Physical patch '$patch_name' is missing from the MSH export." >&2; exit 1;
    }
  done < system/cfdw-patch-types.tsv
  grep -Fq '"fluid"' geometry/dfg_cylinder_re20.msh || {
    echo "Physical volume 'fluid' is missing from the MSH export." >&2; exit 1;
  }
  echo "[2/5] gmshToFoam import"
  gmshToFoam geometry/dfg_cylinder_re20.msh
} 2>&1 | tee "$run_root/log.blockMesh"

# Foundation 14 foamDictionary must address the actual first list item of the
# polyBoundaryMesh. A dotted top-level path would corrupt the boundary file.
while IFS=$'\t' read -r patch_name poly_type engineering_type; do
  [[ -z "$patch_name" || "$patch_name" == \#* ]] && continue
  case "$poly_type" in patch|wall|empty) ;; *) echo "Unsupported patch type '$poly_type'." >&2; exit 1 ;; esac
  case "$poly_type" in
    patch) physical_type=patch ;;
    wall) physical_type=wall ;;
    empty) physical_type=empty ;;
  esac
  type_entry="entry0/${patch_name}/type"
  physical_entry="entry0/${patch_name}/physicalType"
  foamDictionary -entry "$type_entry" -set "$poly_type" constant/polyMesh/boundary
  foamDictionary -entry "$physical_entry" -set "$physical_type" constant/polyMesh/boundary
  actual_type="$(foamDictionary -entry "$type_entry" constant/polyMesh/boundary | awk 'NF{v=$0}END{gsub(/[;[:space:]]/,"",v);print v}')"
  actual_physical="$(foamDictionary -entry "$physical_entry" constant/polyMesh/boundary | awk 'NF{v=$0}END{gsub(/[;[:space:]]/,"",v);print v}')"
  [[ "$actual_type" == "$poly_type" && "$actual_physical" == "$physical_type" ]] || {
    echo "Patch '$patch_name' was not assigned the expected polyPatch type." >&2; exit 1;
  }
done < system/cfdw-patch-types.tsv

for required in points faces owner neighbour boundary; do
  [[ -s "constant/polyMesh/$required" ]] || { echo "gmshToFoam did not produce $required." >&2; exit 1; }
done

{
  echo "[3/5] checkMesh"
  checkMesh -allTopology -allGeometry
} 2>&1 | tee "$run_root/log.checkMesh"
{
  echo "[4/5] foamRun"
  foamRun
} 2>&1 | tee "$run_root/log.foamRun"
{
  echo "[5/5] foamPostProcess"
  foamPostProcess -dict system/cfdworkbenchPostProcessingDict -latestTime
} 2>&1 | tee "$run_root/log.foamPostProcess"

coefficients="$(find postProcessing/cfdwForceCoeffs -type f -name coefficient.dat -print 2>/dev/null | sort -V | tail -n 1)"
probes="$(find postProcessing/cfdwPressureProbes -type f -name p -print 2>/dev/null | sort -V | tail -n 1)"
[[ -n "$coefficients" && -s "$coefficients" ]] || { echo "forceCoeffs output is missing." >&2; exit 1; }
[[ -n "$probes" && -s "$probes" ]] || { echo "Pressure-probe output is missing." >&2; exit 1; }
python3 "$repo_root/scripts/compare_dfg_cylinder.py" "$coefficients" "$probes" \
  --json "$run_root/benchmark-metrics.json" | tee "$run_root/benchmark-comparison.txt"

cp -a -- "$work/." "$run_root/"
cat > "$run_root/M10_DFG_CYLINDER_SUMMARY.md" <<EOF
# DFG 2D-1 Re=20 run

- OpenFOAM: ${WM_PROJECT:-OpenFOAM} ${WM_PROJECT_VERSION}
- Run directory: $run_root
- Benchmark: Schäfer–Turek / FeatFlow DFG 2D-1 stationary Re=20
- Mesh: Gmsh ASCII MSH 2.2, extruded one cell in z; physical patch names retained
- Checks: checkMesh, forceCoeffs, pressure probes, Cd/Cl/delta-p comparison

Review the full logs, convergence history and mesh sensitivity. A single passing
screening comparison does not replace mesh-convergence evidence.
EOF
printf 'DFG Re=20 cylinder artifacts saved to: %s\n' "$run_root"
