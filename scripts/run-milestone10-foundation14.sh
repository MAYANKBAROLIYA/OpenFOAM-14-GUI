#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat >&2 <<'EOF'
Usage: scripts/run-milestone10-foundation14.sh [--only all|poiseuille|cavity|duct] [--output DIRECTORY]

Runs actual OpenFOAM Foundation 14 blockMesh/checkMesh/foamRun/foamPostProcess
on copies staged under Linux-native /tmp. The source cases are never modified.
Results, mesh dictionaries, solver logs and sampled fields are copied to a new
output directory. It then runs the Poiseuille, Ghia cavity and exact-series
square-duct profile comparisons.
EOF
}

only=all
output_base="${CFDWORKBENCH_M10_OUTPUT:-}"
while [[ $# -gt 0 ]]; do
  case "$1" in
    --only)
      [[ $# -ge 2 ]] || { usage; exit 64; }
      only=$2; shift 2 ;;
    --output)
      [[ $# -ge 2 ]] || { usage; exit 64; }
      output_base=$2; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) usage; exit 64 ;;
  esac
done
case "$only" in all|poiseuille|cavity|duct) ;; *) usage; exit 64 ;; esac

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
if [[ -z "$output_base" ]]; then
  output_base="$repo_root/validation-results/M10"
fi
mkdir -p -- "$output_base"
output_base="$(cd -- "$output_base" && pwd -P)"
run_id="$(date -u +%Y%m%dT%H%M%SZ)-$$"
run_root="$output_base/run-$run_id"
mkdir -p -- "$run_root"

if [[ "${CFDWORKBENCH_M10_SKIP_OPENFOAM_ENV:-0}" != "1" && -r /opt/openfoam14/etc/bashrc ]]; then
  # Foundation 14's environment setup probes optional shell variables (for
  # example ZSH_NAME). Keep errexit/pipefail, but temporarily disable nounset
  # while sourcing the vendor environment, then restore the caller's setting.
  nounset_was_enabled=0
  [[ $- == *u* ]] && nounset_was_enabled=1
  set +u
  # shellcheck disable=SC1091
  . /opt/openfoam14/etc/bashrc
  if [[ $nounset_was_enabled -eq 1 ]]; then
    set -u
  fi
fi
if [[ "${WM_PROJECT_VERSION:-}" != "14" ]]; then
  echo "ERROR: OpenFOAM Foundation 14 is required; detected '${WM_PROJECT_VERSION:-unknown}'." >&2
  exit 69
fi
for tool in blockMesh checkMesh foamRun foamPostProcess python3; do
  command -v "$tool" >/dev/null 2>&1 || { echo "ERROR: required command not found: $tool" >&2; exit 69; }
done

echo "M10 run ID: $run_id"
echo "OpenFOAM: ${WM_PROJECT:-OpenFOAM} ${WM_PROJECT_VERSION}"
echo "Results: $run_root"

run_case() {
  local name=$1 source_case=$2 post_dict=$3
  local work status=0 destination
  destination="$run_root/$name"
  work="$(mktemp -d "/tmp/cfdw-m10-${name}.XXXXXX")"
  echo
  echo "========== M10 $name =========="
  cp -a -- "$source_case/." "$work/"
  if [[ -n "$post_dict" ]]; then
    cp -- "$post_dict" "$work/system/cfdworkbenchPostProcessingDict"
  fi
  if [[ ! -s "$work/system/cfdworkbenchPostProcessingDict" ]]; then
    echo "ERROR: sampledSets configuration missing for $name." >&2
    rm -rf -- "$work"
    return 2
  fi
  (
    cd -- "$work"
    echo "[1/4] blockMesh"
    blockMesh 2>&1 | tee log.blockMesh
    echo "[2/4] checkMesh (all topology and geometry checks)"
    checkMesh -allTopology -allGeometry 2>&1 | tee log.checkMesh
    echo "[3/4] foamRun (Foundation 14 incompressibleFluid)"
    foamRun 2>&1 | tee log.foamRun
    echo "[4/4] foamPostProcess sampledSets"
    foamPostProcess -dict system/cfdworkbenchPostProcessingDict -latestTime 2>&1 | tee log.foamPostProcess
  ) || status=$?
  mkdir -p -- "$destination"
  cp -a -- "$work/." "$destination/"
  rm -rf -- "$work"
  if [[ $status -ne 0 ]]; then
    echo "ERROR: $name failed with status $status; captured files preserved in $destination." >&2
    return "$status"
  fi
  echo "Completed OpenFOAM process chain for $name. Engineering acceptance remains profile/checkMesh dependent."
}

if [[ "$only" == all || "$only" == poiseuille ]]; then
  run_case poiseuille "$repo_root/examples/PoiseuilleChannel" \
    "$repo_root/benchmarks/M10/config/poiseuillePostProcessingDict"
fi
if [[ "$only" == all || "$only" == cavity ]]; then
  run_case cavity "$repo_root/benchmarks/M10/2D/LidDrivenCavity" ""
fi
if [[ "$only" == all || "$only" == duct ]]; then
  run_case duct "$repo_root/benchmarks/M10/3D/SquareDuct" ""
fi

convert_sample() {
  local case_name=$1 sample_name=$2 output_name=$3 value_index=$4 profile=$5
  local sample_root sample_file
  sample_root="$run_root/$case_name/postProcessing/cfdwLineSamples"
  [[ -d "$sample_root" ]] || { echo "ERROR: no sampledSets directory for $case_name." >&2; return 2; }
  sample_file="$(find "$sample_root" -mindepth 2 -maxdepth 2 -type f -name "${sample_name}_U.xy" -print | sort -V | tail -n 1)"
  [[ -n "$sample_file" && -s "$sample_file" ]] || {
    echo "ERROR: missing non-empty OpenFOAM sample ${sample_name}_U.xy for $case_name." >&2; return 2;
  }
  if [[ "$profile" == poiseuille ]]; then
    python3 "$repo_root/scripts/foam_sets_to_csv.py" "$sample_file" "$run_root/$case_name/$output_name" \
      --coordinate-index 0 --value-index "$value_index" --profile poiseuille
  else
    python3 "$repo_root/scripts/foam_sets_to_csv.py" "$sample_file" "$run_root/$case_name/$output_name" \
      --coordinate-index 0 --value-index "$value_index"
  fi
}

# Produce actual profile CSVs from the files written by foamPostProcess.
if [[ "$only" == all || "$only" == poiseuille ]]; then
  convert_sample poiseuille poiseuilleMidPlane profile.csv 1 poiseuille
  python3 "$repo_root/scripts/compare_poiseuille.py" "$run_root/poiseuille/profile.csv" \
    --height 0.02 --nu 1e-5 --delta-pressure 0.06 --length 2.0 \
    --max-relative-l2 0.05 --max-relative-bulk-error 0.05 --max-relative-peak-error 0.05 \
    | tee "$run_root/poiseuille/benchmark-comparison.txt"
fi
if [[ "$only" == all || "$only" == cavity ]]; then
  convert_sample cavity uCentreline u-profile.csv 1 generic
  convert_sample cavity vCentreline v-profile.csv 2 generic
  python3 "$repo_root/scripts/compare_ghia_cavity.py" \
    --u-profile "$run_root/cavity/u-profile.csv" --v-profile "$run_root/cavity/v-profile.csv" \
    --json "$run_root/cavity/benchmark-metrics.json" \
    | tee "$run_root/cavity/benchmark-comparison.txt"
fi
if [[ "$only" == all || "$only" == duct ]]; then
  convert_sample duct midDuct profile.csv 1 poiseuille
  python3 "$repo_root/scripts/compare_rectangular_duct.py" "$run_root/duct/profile.csv" \
    --height 0.02 --width 0.02 --nu 1e-5 --delta-pressure 0.06 --length 2.0 \
    --sample-z 0.01 --max-relative-l2 0.10 --json "$run_root/duct/benchmark-metrics.json" \
    | tee "$run_root/duct/benchmark-comparison.txt"
fi

if [[ "$only" == all ]]; then
  echo "[M10 audit] verifying actual logs, non-zero time, sampled fields and numerical comparison reports"
  python3 "$repo_root/scripts/validate_milestone10.py" audit-run --run-root "$run_root" \
    --json "$run_root/openfoam-run-audit.json" || {
      echo "ERROR: one or more M10 run audits need attention. Logs and result files are preserved." >&2
      exit 1
    }
fi

cat > "$run_root/M10_RUN_SUMMARY.md" <<EOF
# M10 OpenFOAM Foundation 14 run

- Run ID: $run_id
- OpenFOAM: ${WM_PROJECT:-OpenFOAM} ${WM_PROJECT_VERSION}
- UTC start: $(date -u +%Y-%m-%dT%H:%M:%SZ)
- Selection: $only
- Output: $run_root

This folder contains staged case copies, blockMesh/checkMesh/foamRun/foamPostProcess logs, final time directories, actual sampled profile data, and engineering comparison outputs. Review every checkMesh warning and solver residual history. A zero process exit code alone is not numerical validation.
EOF

echo
printf 'M10 run artifacts saved to: %s\n' "$run_root"
