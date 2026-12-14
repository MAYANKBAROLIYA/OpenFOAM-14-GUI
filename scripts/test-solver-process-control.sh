#!/usr/bin/env bash
set -euo pipefail

command -v cc >/dev/null || { echo "a C compiler is required" >&2; exit 77; }
command -v ps >/dev/null || { echo "ps is required" >&2; exit 77; }
command -v tar >/dev/null || { echo "tar is required" >&2; exit 77; }

tmp=$(mktemp -d)
wrapper_pid=
solver_child_pid=
cleanup() {
    if [[ -n ${solver_child_pid:-} ]] && kill -0 "$solver_child_pid" 2>/dev/null; then
        kill -KILL "$solver_child_pid" 2>/dev/null || true
    fi
    if [[ -n ${wrapper_pid:-} ]] && kill -0 "$wrapper_pid" 2>/dev/null; then
        kill -KILL "$wrapper_pid" 2>/dev/null || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT

# A tiny native test process makes argv[0] begin with the fake foamRun path,
# allowing this test to exercise the same command-prefix verification as WSL.
# It writes solver-like output into its current working directory before waiting.
cat > "$tmp/foamRun.c" <<'C'
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static volatile sig_atomic_t stop_requested = 0;
static void on_term(int signal_number) { (void)signal_number; stop_requested = 1; }
static void write_result(const char *path, const char *value)
{
    FILE *file = fopen(path, "w");
    if (file != NULL) { fputs(value, file); fclose(file); }
}
int main(void)
{
    struct sigaction action = {0};
    action.sa_handler = on_term;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, 0);
    mkdir("0.1", 0755);
    mkdir("postProcessing", 0755);
    mkdir("postProcessing/probe", 0755);
    write_result("0.1/U", "staged solver result\n");
    write_result("postProcessing/probe/values.dat", "probe output\n");
    while (!stop_requested) pause();
    return 143;
}
C
cc -Wall -Wextra -Werror -O2 "$tmp/foamRun.c" -o "$tmp/foamRun"

# Mirrors the production solver wrapper: paths containing whitespace are
# staged under /tmp, only solver outputs are copied back, signals are forwarded,
# the foamRun child is reaped and the case-local PID marker is removed.
launch_wrapper='set -o pipefail; bashrc=$1; case_root=$2; pidfile=$3; shift 3; solver_pid=; stage_root=; run_dir=$case_root; if [ ! -r "$bashrc" ]; then exit 73; fi; . "$bashrc" >/dev/null 2>&1 || exit 73; case "$case_root" in *[[:space:]]*) stage_root=$(mktemp -d "$TMPDIR/cfdw-m6-run.XXXXXX") || exit 76; run_dir="$stage_root/case"; mkdir -p -- "$run_dir" || { rm -rf -- "$stage_root"; exit 76; }; if ! (cd -- "$case_root" && tar --exclude="./.cfdworkbench" --exclude="./constant/geometry" -cf - .) | (cd -- "$run_dir" && tar -xf -); then rm -rf -- "$stage_root"; stage_root=; exit 76; fi ;; esac; cleanup_solver_state() { rm -f -- "$pidfile"; if [ -n "$stage_root" ]; then rm -rf -- "$stage_root"; fi; }; trap cleanup_solver_state EXIT; cd -- "$run_dir" || exit 72; mkdir -p -- "${pidfile%/*}" || exit 74; rm -f -- "$pidfile"; forward_solver_signal() { if [ -n "$solver_pid" ]; then kill -TERM "$solver_pid" 2>/dev/null || true; fi; }; trap forward_solver_signal TERM INT HUP; "$@" & solver_pid=$!; if ! printf "%s\n" "$solver_pid" > "$pidfile"; then kill -TERM "$solver_pid" 2>/dev/null || true; wait "$solver_pid" 2>/dev/null || true; exit 75; fi; if wait "$solver_pid"; then status=0; else status=$?; fi; solver_pid=; if [ -n "$stage_root" ]; then sync_failed=0; for result_dir in "$run_dir"/*; do [ -d "$result_dir" ] || continue; result_name=${result_dir##*/}; if [[ "$result_name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ ]] && [ "$result_name" != 0 ]; then mkdir -p -- "$case_root/$result_name" && cp -a -- "$result_dir"/. "$case_root/$result_name"/ || sync_failed=1; fi; done; for result_name in postProcessing VTK; do if [ -d "$run_dir/$result_name" ]; then mkdir -p -- "$case_root/$result_name" && cp -a -- "$run_dir/$result_name"/. "$case_root/$result_name"/ || sync_failed=1; fi; done; if [ $sync_failed -ne 0 ]; then [ "$status" -ne 0 ] || status=76; else echo "CFD Workbench: staged solver outputs copied back." >&2; fi; fi; exit "$status"'
stop_wrapper='pidfile=$1; signal=$2; case "$signal" in TERM|KILL) ;; *) exit 64 ;; esac; i=0; while [ ! -s "$pidfile" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done; [ -s "$pidfile" ] || exit 0; solver_pid=$(cat -- "$pidfile") || exit 65; case "$solver_pid" in ""|*[!0-9]*) exit 65 ;; esac; solver_args=$(ps -p "$solver_pid" -o args= 2>/dev/null || true); case "$solver_args" in foamRun|foamRun\ *|*/foamRun|*/foamRun\ *) kill -s "$signal" "$solver_pid" ;; *) rm -f -- "$pidfile" ;; esac'

run_case() {
    local escalation=$1
    local case_root="$tmp/Case With Spaces"
    local pidfile="$case_root/.cfdworkbench/foamRun.pid"
    mkdir -p "$case_root/constant/geometry" "$case_root/.cfdworkbench" "$case_root/0"
    printf 'source MSH stays in original case\n' > "$case_root/constant/geometry/source.msh"
    printf 'persistent log stays in original case\n' > "$case_root/.cfdworkbench/foamRun.log"
    printf 'initial field\n' > "$case_root/0/U"
    rm -f "$pidfile"
    TMPDIR="$tmp" bash -c "$launch_wrapper" cfdworkbench /dev/null "$case_root" "$pidfile" "$tmp/foamRun" &
    wrapper_pid=$!
    for _ in $(seq 1 50); do [[ -s "$pidfile" ]] && break; sleep 0.1; done
    [[ -s "$pidfile" ]] || { echo "FAIL: solver PID marker was not created" >&2; return 1; }
    local solver_pid
    solver_pid=$(cat "$pidfile")
    solver_child_pid=$solver_pid
    [[ $(ps -p "$solver_pid" -o args=) == "$tmp/foamRun"* ]] || {
        echo "FAIL: PID marker did not resolve to fake foamRun" >&2; return 1;
    }

    if [[ $escalation == 1 ]]; then
        # Freeze the child so SIGTERM stays pending; then test SIGKILL escalation.
        kill -STOP "$solver_pid"
    fi
    bash -c "$stop_wrapper" cfdworkbench "$pidfile" TERM
    if [[ $escalation == 1 ]]; then
        sleep 0.2
        kill -0 "$solver_pid" 2>/dev/null || { echo "FAIL: stopped solver disappeared before escalation" >&2; return 1; }
        bash -c "$stop_wrapper" cfdworkbench "$pidfile" KILL
    fi

    set +e
    wait "$wrapper_pid"
    local result=$?
    set -e
    wrapper_pid=
    solver_child_pid=
    [[ ! -e "$pidfile" ]] || { echo "FAIL: wrapper did not remove solver PID marker" >&2; return 1; }
    [[ -f "$case_root/0.1/U" ]] || { echo "FAIL: staged numeric time directory was not copied back" >&2; return 1; }
    [[ -f "$case_root/postProcessing/probe/values.dat" ]] || { echo "FAIL: staged postProcessing output was not copied back" >&2; return 1; }
    grep -q 'source MSH stays' "$case_root/constant/geometry/source.msh" || { echo "FAIL: original MSH geometry was changed" >&2; return 1; }
    grep -q 'persistent log stays' "$case_root/.cfdworkbench/foamRun.log" || { echo "FAIL: case-local Workbench log was changed" >&2; return 1; }
    if [[ $escalation == 1 ]]; then
        [[ $result -eq 137 ]] || { echo "FAIL: SIGKILL escalation exit was $result, expected 137" >&2; return 1; }
    else
        [[ $result -eq 143 ]] || { echo "FAIL: SIGTERM exit was $result, expected 143" >&2; return 1; }
    fi
    rm -rf "$case_root"
}

run_case 0
run_case 1
echo "PASS: supervised foamRun handles space-containing case paths, stages under /tmp, copies results back, forwards SIGTERM, escalates to SIGKILL, reaps the child and preserves source geometry/logs."
