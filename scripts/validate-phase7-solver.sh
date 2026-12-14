#!/usr/bin/env bash
set -euo pipefail

usage() {
    echo "Usage: $0 <case-directory> [--run]" >&2
    echo "Without --run, validates Foundation 14 dictionaries and foamRun availability." >&2
    echo "With --run, executes foamRun to the case's own stopAt/endTime control." >&2
}

if [[ $# -lt 1 || $# -gt 2 ]]; then usage; exit 64; fi
case_dir=$1
run_solver=false
if [[ ${2:-} == "--run" ]]; then run_solver=true; elif [[ $# -eq 2 ]]; then usage; exit 64; fi

if [[ ! -d "$case_dir" ]]; then
    echo "ERROR: case directory does not exist: $case_dir" >&2
    exit 66
fi
case_dir=$(cd -- "$case_dir" && pwd -P)
if [[ ! -f "$case_dir/system/controlDict" ]]; then
    echo "ERROR: not an OpenFOAM case (system/controlDict missing): $case_dir" >&2
    exit 66
fi

if [[ -r /opt/openfoam14/etc/bashrc ]]; then
    # shellcheck disable=SC1091
    . /opt/openfoam14/etc/bashrc
else
    echo "ERROR: /opt/openfoam14/etc/bashrc is not readable." >&2
    exit 69
fi

if [[ ${WM_PROJECT_VERSION:-} != "14" ]]; then
    echo "ERROR: expected OpenFOAM Foundation 14; found '${WM_PROJECT_VERSION:-unknown}'." >&2
    exit 70
fi

stage_root=
run_dir=$case_dir
sync_staged_outputs() {
    [[ -n "$stage_root" ]] || return 0
    local sync_failed=0 result_dir result_name
    for result_dir in "$run_dir"/*; do
        [[ -d "$result_dir" ]] || continue
        result_name=${result_dir##*/}
        if [[ "$result_name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ && "$result_name" != 0 ]]; then
            mkdir -p -- "$case_dir/$result_name" \
                && cp -a -- "$result_dir"/. "$case_dir/$result_name"/ || sync_failed=1
        fi
    done
    for result_name in postProcessing VTK; do
        if [[ -d "$run_dir/$result_name" ]]; then
            mkdir -p -- "$case_dir/$result_name" \
                && cp -a -- "$run_dir/$result_name"/. "$case_dir/$result_name"/ || sync_failed=1
        fi
    done
    if [[ -f "$run_dir/log.phase7.foamRun" ]]; then
        cp -f -- "$run_dir/log.phase7.foamRun" "$case_dir/log.phase7.foamRun" || sync_failed=1
    fi
    if [[ $sync_failed -ne 0 ]]; then
        echo "WARNING: some staged solver results could not be copied back to the original case." >&2
        return 76
    fi
    echo "Staged solver output has been copied back to the original case."
}
cleanup() {
    local original_status=$? sync_status=0
    trap - EXIT
    if [[ -n "$stage_root" ]]; then
        set +e
        sync_staged_outputs
        sync_status=$?
        set -e
        if [[ $original_status -eq 0 && $sync_status -ne 0 ]]; then
            original_status=$sync_status
        fi
        rm -rf -- "$stage_root"
    fi
    exit "$original_status"
}

# OpenFOAM Foundation 14 rejects whitespace in its physical case cwd. Stage
# only such cases under Linux /tmp; no-space legacy cases stay in place.
case "$case_dir" in
    *[[:space:]]*)
        stage_root=$(mktemp -d /tmp/cfdw-m6-validate.XXXXXX)
        run_dir="$stage_root/case"
        mkdir -p -- "$run_dir"
        if ! (cd -- "$case_dir" && tar --exclude='./.cfdworkbench' --exclude='./constant/geometry' -cf - .) \
            | (cd -- "$run_dir" && tar -xf -); then
            echo "ERROR: failed to stage case under /tmp; OpenFOAM was not started." >&2
            rm -rf -- "$stage_root"
            stage_root=
            exit 76
        fi
        echo "Using a space-free Linux /tmp staging copy for OpenFOAM commands."
        ;;
esac
trap cleanup EXIT
cd -- "$run_dir"

for required in 0/U 0/p system/fvSchemes system/fvSolution constant/polyMesh/points \
                constant/polyMesh/faces constant/polyMesh/owner constant/polyMesh/neighbour \
                constant/polyMesh/boundary constant/polyMesh/cellZones; do
    if [[ ! -s "$required" ]]; then
        echo "ERROR: required solver input is missing or empty: $required" >&2
        exit 66
    fi
done

solver=$(foamDictionary system/controlDict -entry solver -value)
if [[ -z "$solver" ]]; then
    echo "ERROR: controlDict has no solver entry; Foundation 14 foamRun cannot select a solver module." >&2
    exit 65
fi

start_from=$(foamDictionary system/controlDict -entry startFrom -value 2>/dev/null || true)
stop_at=$(foamDictionary system/controlDict -entry stopAt -value 2>/dev/null || true)
end_time=$(foamDictionary system/controlDict -entry endTime -value 2>/dev/null || true)
printf 'Foundation version : %s\nSolver module       : %s\nstartFrom           : %s\nstopAt              : %s\nendTime             : %s\nCase                : %s\n' \
    "$WM_PROJECT_VERSION" "$solver" "${start_from:-default}" "${stop_at:-default}" "${end_time:-default}" "$case_dir"

echo "--- foamRun -help preflight ---"
foamRun -help >/dev/null

echo "PASS: Foundation 14 dictionaries, converted polyMesh and foamRun executable preflight passed."

if [[ "$run_solver" == true ]]; then
    echo "--- Starting real foamRun (explicit --run requested) ---"
    set -o pipefail
    foamRun 2>&1 | tee log.phase7.foamRun
    echo "PASS: foamRun exited with code 0. Review log.phase7.foamRun and written time directories."
fi
