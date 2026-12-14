# OpenFOAM solver execution and control (Phase 7)

## Purpose and scope

Phase 7 adds case-aware execution of OpenFOAM Foundation 14 `foamRun` through the existing WSL2 / `QProcess` adapter. It does not implement or replace a numerical solver. It does not add pause/resume, residual plots, continuity diagnostics, force coefficient calculation or field visualization; those remain later phases.

## User workflow

1. Create/open a CFD Workbench project and prepare a complete OpenFOAM case through the existing mesh and physics workflows.
2. Use **Tools → Detect WSL / OpenFOAM** and confirm Ubuntu WSL2 plus OpenFOAM Foundation 14 are detected.
3. Choose **Solution → Run Simulation…**.
4. Select the case directory, then choose either:
   - **Use controlDict** — pass no time selector and leave `startFrom`, `startTime`, `stopAt` and `endTime` in controlDict authoritative.
   - **Resume from latest time** — append `-latestTime` to the `foamRun` argv. This resumes from the latest existing numeric time directory when the case has one.
5. Observe state, `Time =` messages and solver output. Standard output and standard error are mirrored to the UI and appended to `<case>/.cfdworkbench/foamRun.log`.
6. Use **Solution → Stop Simulation** to request SIGTERM. If the supervised `foamRun` remains alive eight seconds later, the runner attempts SIGKILL. The close-window guard requests a stop and keeps the workbench open if the run does not finish within its 12-second wait.

The app does not rewrite case dictionaries when a start mode is selected. On the latest-time mode, the progress bar is indeterminate because the initial time is not probed before execution; the current simulation time still updates from log lines.

## Case preflight

`src/backends/openfoam/solver_execution.*` is a dependency-free service. It checks that the selected folder contains `system/controlDict`, bounds the controlDict file size, strips line/block comments, and parses:

- `solver`
- `startFrom`
- `stopAt`
- `startTime`
- `endTime`

The solver module name must match a conservative identifier grammar. `startFrom` is checked against `firstTime`, `startTime` and `latestTime`. If `stopAt endTime` and both times are available, `endTime` must exceed `startTime`. The service is not a complete OpenFOAM dictionary parser; Foundation 14 `foamDictionary` is authoritative.

Before launch, the GUI also checks for `0/U`, `0/p`, `system/fvSchemes`, `system/fvSolution` and `constant/polyMesh/boundary`. It does not automatically run `blockMesh` or `checkMesh`; mesh creation/quality validation remains an explicit prior workflow.

## WSL process supervision

The WSL launch uses `wsl.exe` via `QProcess::setProgram()` / `setArguments()`. User-controlled values (distribution, bashrc path, case path, PID file, solver args) are passed as argv data; they are not concatenated into the fixed Bash script.

The fixed wrapper:

- sources `/opt/openfoam14/etc/bashrc`;
- changes to the selected Linux case path;
- creates `.cfdworkbench` and removes a stale `foamRun.pid` marker;
- starts `foamRun` as a child and records `$!` in the marker;
- forwards unexpected wrapper termination signals to the child;
- waits for and reaps the child, propagates the exit status, and removes the marker through an EXIT trap;
- sends SIGTERM to and reaps the child if writing the PID marker fails.

The stop helper waits briefly for the marker, checks it contains a numeric PID, queries that PID's command line, and signals it only when the command itself starts with `foamRun` or the expected executable path (not when `foamRun` appears only as an incidental argument). Stop sends SIGTERM; after eight seconds the runner tries SIGKILL. This targets the single `foamRun` process. It is not MPI rank/process-tree management and does not claim to terminate unrelated descendants.

The PID marker is transient state, not a durable job database. A forced application termination or WSL crash may leave stale state; the launch wrapper removes the previous marker before a new run, and the stop helper removes stale markers when the PID no longer matches a `foamRun` process.

## Output and status

- stdout and stderr are kept separate for UI colouring and appended into the same log file.
- `Time = <number>` lines from stdout update current simulation time.
- An end-time percentage estimate is displayed only when the run respects controlDict, `stopAt endTime`, and finite start/end values are available.
- Completion is reported from the wrapper process exit code and exit status. Solver errors printed on stdout can still occur with a zero process exit; interpret OpenFOAM logs and written fields as authoritative before accepting a case.
- The captured in-memory output history is bounded; the per-case log file retains the stream on disk.

## Local verification vs target-machine verification

Portable tests cover the preflight parser, argv generation, time-line parser, stop command construction and a Linux shell/PID smoke test of the launch/stop wrapper pattern. They do not run OpenFOAM Foundation 14 or exercise Windows `wsl.exe`.

On the target Windows machine, use:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

Then validate a complete case without executing it:

```powershell
.\scripts\verify-phase7.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateCase `
  -CaseDirectory "C:\path\to\OpenFOAMCase"
```

Only add `-RunSolver` when the case is ready to run to its own `controlDict` stop condition. The script prompts for explicit confirmation. A real case should be small and time-bounded for the first acceptance run. Inspect `foamRun.log`, solver exit status and generated time directories. No benchmark is valid until the solution is compared with an analytical or documented reference using recorded mesh, schemes, BCs and convergence criteria.
