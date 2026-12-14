# New chat handoff — CFD Workbench after Milestone 7

Read `docs/HANDOFF_CURRENT.md` first, then this file and:

- `docs/MILESTONE_07_SOLVER_MONITORING_REPORT.md`
- `docs/MILESTONE_07_VERIFICATION.md`
- `docs/MILESTONE_06_SOLVER_EXECUTION_REPORT.md`
- `docs/MILESTONE_06_VERIFICATION.md`
- `docs/MILESTONE_05_FINAL_ACCEPTANCE.md` (if present in this source tree)

## Main objective

Continue building a commercial-quality native Windows CFD Workbench inspired by ANSYS Fluent, using C++17, Qt 6 Widgets, OpenCASCADE and Gmsh with OpenFOAM Foundation 14 in WSL2 as the current solver backend. Preserve the existing M0–M7 implementation, legacy 2D workflows, CAD import/viewport, mesh and engineering-model features. Do not rewrite the numerical solver or the accepted M5/M6 execution flow just to add UI features.

## Baseline and package

This checkpoint was built from the user-uploaded working source archive `MILESTONE_05_CHECK_MESH_FIX_HANDOFF.zip`. It contains cumulative prior working-tree changes; these changes were intentionally preserved. The source package delivered for this checkpoint is `CFDWorkbench_M7_DropIn_Source.zip`, with project files at archive root. The package excludes generated `build/` directories; preserve the Git metadata and source tree. Application version remains 0.8.0.

Branch in this working copy: `milestone-7-solver-monitoring`. Uploaded baseline commit: `5bc8e00` (the received ZIP's working tree contained additional M5/M6 changes). Do not reset to the branch's historical clean commit or discard pre-existing modifications in the received archive.

## What M7 added

1. Reused the existing Phase 8 monitoring docks/services: Residuals, Mass Balance, Force Monitoring and Simulation Progress.
2. Fixed parser support for Foundation 14's `Time = 0.001s` output (optional trailing seconds suffix).
3. Added distinct time-update count and latest positive observed time increment to the monitor data/UI. Duplicate times are ignored; non-monotonic/restart records clear the latest increment.
4. Retained asynchronous bounded `postProcessing` reads; no solver/case changes are made by the monitors.
5. Fixed M5 polyPatch conversion permanently. The script now writes `entry0/<patch>/type` and `entry0/<patch>/physicalType`, reads values back and refuses to commit if they do not match the configured patch. The prior dotted top-level `walls.type wall;` bug is not generated.
6. Kept strict M6 preflight; it continues to reject missing or incorrectly typed M5 meshes.
7. Added regression coverage and a synthetic parser benchmark target.

## Test results

- GCC 14.2 Debug portable build, GUI off: 33/33 CTest passed.
- GCC 14.2 Release portable build, GUI off: 33/33 CTest passed.
- M5 conversion shell mock, M7 structure test, Python syntax and `git diff --check`: passed.
- Synthetic parser throughput: Debug 21.7k lines/s; Release 77.9k lines/s over 400,000 generated lines. This is not a CFD benchmark.

Native Windows MSVC 2022 + Qt 6.12 GUI was not built in the Linux validation environment. Foundation 14 `foamDictionary` was mocked for conversion regression tests; target-machine re-conversion should verify the nested patch output. User's previous real M6 run passed preflight and executed `foamRun` after temporary correction, but it was a zero-flow/trivial solution and does not validate meaningful live monitoring or physical accuracy.

## M5 patch fix — crucial detail

Old generated boundary files contained a valid list but got an invalid top-level `walls.type wall;` entry from the old dotted foamDictionary path. New converter uses Foundation 14 list-aware paths `entry0/<patch>/type` and `entry0/<patch>/physicalType`, normalizes and checks readback before checkMesh/commit. Do not remove this verification or weaken M6's expected patch-type preflight. Test via a fresh disposable case; don't overwrite the user's known-good case as the first test.

## Monitoring interpretation constraints

- Residuals and continuity come from actual solver stdout.
- Force `Cd/Cl/Cm` comes only from actual coefficient tables.
- Mass balance is reported only from synchronous, matching named inlet/outlet flux outputs and consistent quantity type.
- No function objects or case dictionaries are auto-added.
- Progress percentage is an estimate from controlDict time bounds, not convergence.
- Time-update count is observed unique `Time` records in the current monitor session, not a solver iteration counter.
- Current test4 checkMesh warning (72 cells with determinant <0.001) remains visible; do not suppress it.

## Next tasks / acceptance gates

1. Ask user to build/run the new source on Windows using the installed toolchain. Do not assume compile/launch success just because portable core tests pass.
2. Verify the new Residuals/Force/Mass Balance/Progress panels in the GUI.
3. Generate a disposable M5 case with a wall and/or symmetry patch; verify actual Foundation 14 `foamDictionary` readback and resulting `constant/polyMesh/boundary` structure.
4. Run a non-zero inlet-flow case from a whitespace-containing Windows/OneDrive path. Check time suffix handling, live residual/continuity updates, `/tmp` staging and copy-back.
5. If case emits function-object coefficient/flux data, verify force and mass-balance plots. Otherwise report these as unavailable rather than inventing values.
6. Verify Stop/latestTime restart and logs; compare non-zero flow against an analytical or trusted reference before making numerical-accuracy claims.

Do not start new solver algorithms, change discretization or alter user dictionaries as part of these M7 acceptance checks. Keep the existing solver untouched.
