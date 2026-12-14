#!/usr/bin/env bash
# Run this inside the user's OpenFOAM Foundation 14 environment after the
# generated Gmsh mesh has been converted and inspected with checkMesh.
set -Eeuo pipefail

usage() {
    cat <<'USAGE'
Usage:
  ./scripts/validate-eulerian-foundation14.sh <case-directory>

Optional:
  CFDW_OPENFOAM_BASHRC=/path/to/OpenFOAM-14/etc/bashrc

This target-machine acceptance script verifies the Foundation release,
native multiphaseEuler module selection, phase-specific files and interaction
dictionaries; runs checkMesh and foamRun; and confirms saved phase fields and
alpha-bound / phase-volume diagnostic output for every declared phase.

It does not certify a case-specific conservation tolerance or benchmark error.
Compare the generated results with the Foundation 14 bubbleColumn / fluidised
bed reference case and record mesh, time-step, model coefficients and norms.
USAGE
}

if [[ $# -ne 1 || "$1" == "-h" || "$1" == "--help" ]]; then
    usage
    exit $(( $# == 1 ? 0 : 2 ))
fi

case_dir=$(cd "$1" && pwd -P)
if [[ -n "${CFDW_OPENFOAM_BASHRC:-}" ]]; then
    [[ -r "$CFDW_OPENFOAM_BASHRC" ]] || {
        echo "ERROR: CFDW_OPENFOAM_BASHRC is not readable: $CFDW_OPENFOAM_BASHRC" >&2
        exit 2
    }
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
    system/cfdworkbenchEulerianDiagnostics system/cfdw-eulerian.properties \
    constant/phaseProperties constant/momentumTransfer constant/heatTransfer constant/g \
    0/p_rgh; do
    [[ -s "$case_dir/$required" ]] || {
        echo "ERROR: required Eulerian case file is missing or empty: $required" >&2
        exit 3
    }
done

solver=$(foamDictionary "$case_dir/system/controlDict" -entry solver -value 2>&1 | tail -n1 | tr -d '\r')
if grep -Eq '^[[:space:]]*application[[:space:]]' "$case_dir/system/controlDict"; then
    echo "ERROR: Foundation 14 foamRun cases select the solver module with the native solver entry; a legacy application entry must not be present." >&2
    exit 3
fi
[[ "$solver" == "multiphaseEuler" ]] || {
    echo "ERROR: expected controlDict solver=multiphaseEuler; got '$solver'." >&2
    exit 3
}

phase_count=$(awk -F= '$1 == "phase_count" { print $2; exit }' "$case_dir/system/cfdw-eulerian.properties")
[[ "$phase_count" =~ ^[2-8]$ ]] || {
    echo "ERROR: expected 2-8 declared phases in system/cfdw-eulerian.properties; got '$phase_count'." >&2
    exit 3
}

phases=()
for ((index=0; index<phase_count; ++index)); do
    phase=$(awk -F= -v key="phase.$index" '$1 == key { print $2; exit }' "$case_dir/system/cfdw-eulerian.properties")
    [[ "$phase" =~ ^[A-Za-z][A-Za-z0-9_]*$ ]] || {
        echo "ERROR: invalid or missing phase.$index entry in Eulerian metadata: '$phase'." >&2
        exit 3
    }
    phases+=("$phase")
    for required in \
        "0/alpha.$phase" "0/U.$phase" "0/e.$phase" \
        "constant/physicalProperties.$phase" "constant/momentumTransport.$phase"; do
        [[ -s "$case_dir/$required" ]] || {
            echo "ERROR: required Eulerian phase file is missing or empty: $required" >&2
            exit 3
        }
    done
    grep -Eq "^[[:space:]]*${phase}[[:space:]]*$" "$case_dir/constant/phaseProperties" || {
        echo "ERROR: constant/phaseProperties has no model block for phase '$phase'." >&2
        exit 3
    }
    grep -Fq "fields (alpha.$phase);" "$case_dir/system/cfdworkbenchEulerianDiagnostics" || {
        echo "ERROR: Eulerian diagnostics do not contain alpha.$phase." >&2
        exit 3
    }
done

# Confirm the generated native transfer sections are not empty placeholders.
grep -Eq '^[[:space:]]*type[[:space:]]+SchillerNaumann;' "$case_dir/constant/momentumTransfer" || {
    echo "ERROR: no SchillerNaumann drag model found in constant/momentumTransfer." >&2
    exit 3
}
grep -Eq '^[[:space:]]*type[[:space:]]+constantCoefficient;' "$case_dir/constant/momentumTransfer" || {
    echo "ERROR: no constantCoefficient virtual-mass model found in constant/momentumTransfer." >&2
    exit 3
}

printf '\n[1/2] Running Foundation 14 checkMesh...\n'
mesh_log="$case_dir/log.checkMesh.eulerian-validation"
if ! checkMesh -case "$case_dir" -allTopology -allGeometry 2>&1 | tee "$mesh_log"; then
    echo "ERROR: checkMesh failed. Inspect $mesh_log" >&2
    exit 4
fi
if ! grep -Eqi 'Mesh OK|Mesh OK\.' "$mesh_log"; then
    echo "ERROR: checkMesh did not report an explicit Mesh OK result. Inspect $mesh_log" >&2
    exit 4
fi

printf '\n[2/2] Running Foundation 14 foamRun (solver module: multiphaseEuler)...\n'
run_log="$case_dir/log.foamRun.eulerian-validation"
if ! (cd "$case_dir" && foamRun 2>&1) | tee "$run_log"; then
    echo "ERROR: foamRun failed. Inspect $run_log" >&2
    exit 5
fi
if grep -Eqi 'FOAM FATAL|FOAM ABORT' "$run_log"; then
    echo "ERROR: OpenFOAM reported a fatal error. Inspect $run_log" >&2
    exit 5
fi

latest_time_dir=$(find "$case_dir" -mindepth 1 -maxdepth 1 -type d -printf '%f\n' \
    | awk '/^[0-9]+([.][0-9]+)?$/ { print }' | sort -V | tail -n1)
[[ -n "$latest_time_dir" ]] || {
    echo "ERROR: foamRun did not create a numeric time directory." >&2
    exit 6
}

for phase in "${phases[@]}"; do
    [[ -s "$case_dir/$latest_time_dir/alpha.$phase" ]] || {
        echo "ERROR: no saved alpha.$phase in time $latest_time_dir." >&2
        exit 6
    }
    [[ -s "$case_dir/$latest_time_dir/U.$phase" ]] || {
        echo "ERROR: no saved U.$phase in time $latest_time_dir." >&2
        exit 6
    }
    bounds_dir="$case_dir/postProcessing/alphaBounds_$phase"
    volume_dir="$case_dir/postProcessing/alphaVolume_$phase"
    [[ -d "$bounds_dir" && -n "$(find "$bounds_dir" -type f -print -quit 2>/dev/null)" ]] || {
        echo "ERROR: alphaBounds diagnostic output missing for phase '$phase'." >&2
        exit 6
    }
    [[ -d "$volume_dir" && -n "$(find "$volume_dir" -type f -print -quit 2>/dev/null)" ]] || {
        echo "ERROR: alphaVolume diagnostic output missing for phase '$phase'." >&2
        exit 6
    }
done

cat <<SUMMARY

Foundation 14 Eulerian runtime smoke checks completed successfully.
  Case:              $case_dir
  Solver module:     $solver
  Phases:            ${phases[*]}
  Latest saved time: $latest_time_dir
  Mesh log:          $mesh_log
  Solver log:        $run_log

Review each alphaBounds_<phase> output for extrema in [0, alphaMax] (allowing
small numerical tolerance). Check that phase fractions remain physically
bounded and that the phase fractions sum to approximately one in cells where
the model assumes a fully occupied mixture. Compare alphaVolume_<phase>
against expected mass/volume transfer for the chosen case. For a suitable
reference case, compare against Foundation 14 bubbleColumn or fluidisedBed
results; report mesh and time-step refinement rather than treating this smoke
check as a numerical benchmark certification.
SUMMARY
