# Milestone 7 — Solver Monitoring and M5 Patch-Type Correction

**Application version:** 0.8.0  
**Checkpoint:** cumulative M0–M7 source snapshot  
**Date:** 23 November 2026

## Objective

Add dependable solver monitoring to the existing CFD Workbench without replacing the accepted M5 case-generation/conversion workflow or M6 WSL solver-execution workflow. Include the permanent M5 boundary-patch correction discovered during M6 acceptance.

## Implementation

### Solver monitoring

The submitted working tree already contained the Phase 8 monitoring foundation. M7 preserves and carries it forward rather than creating a second monitoring architecture:

- **Residuals:** incremental stdout parsing and per-field final-residual history; the UI plots reported values on a logarithmic axis and displays latest residual/iteration data.
- **Continuity:** plots the reported `sum local`, `global` and `cumulative` continuity-error values.
- **Mass balance:** reads available named inlet/outlet flow tables and reports relative signed-flux imbalance only when patch samples are synchronous and share a compatible quantity type. It does not infer mass flow from volumetric flow or invent missing measurements.
- **Force coefficients:** reads available `Cd`, `Cl` and `Cm` columns from OpenFOAM coefficient tables. It does not calculate synthetic forces from pressure or velocity fields.
- **Simulation progress:** reports solver state/time and the existing controlDict time-range estimate. It now also reports distinct time records observed and the latest positive time increment.
- **Post-processing refresh:** retains bounded asynchronous scanning of `postProcessing` while the solver runs, with a final refresh after completion.

A concrete parser gap was corrected: Foundation 14 logs can print `Time = 0.001s`; the previous time parser accepted only a bare numeric time and therefore missed this record. The parser now accepts an optional trailing `s` (with or without a separating space), while rejecting arbitrary trailing text and non-finite values. The monitor counts distinct time updates, ignores duplicates, computes the difference only across monotonically increasing records, and clears the displayed increment for a non-monotonic/restarted segment. The Simulation Progress panel displays these observed values without calling the count an absolute OpenFOAM iteration number.

The monitor remains observational. It does not alter `controlDict`, `fvSolution`, time-step controls, solver algorithms, mesh, or OpenFOAM function objects. Force and boundary-flow panels show unavailable states until the case writes suitable tables.

### Permanent M5 wall/symmetry patch fix

The M5 conversion script previously ran `foamDictionary -entry "${patch_name}.type" ...`. On Foundation 14 this wrote a dotted top-level keyword such as `walls.type wall;`, leaving the actual `walls { type patch; }` entry unchanged. This caused the strict M6 preflight to reject a converted wall patch.

The conversion script now addresses the actual boundary-list entry using Foundation 14 list-aware paths:

- `entry0/<patch-name>/type`
- `entry0/<patch-name>/physicalType`

For configured `patch`, `wall` and `symmetryPlane` types, the script sets both values, reads them back, normalizes the returned values and checks that they match the requested values. Conversion exits with an explicit error if either value fails verification. Because this validation happens before the transactional `polyMesh` commit, an incorrectly typed mesh is not committed. The invalid top-level dotted entry is no longer generated.

The M5 M6 preflight remains strict and unchanged. It still requires the converted mesh, correct physical patch names/types and physical cell zones. The user's temporary edit to the current `test4` case is not needed for newly converted cases after this source fix; that existing case remains manually corrected and should not be regenerated merely to pick up the fix.

Regression coverage now includes a multiline OpenFOAM boundary-list fixture, all four named patches, nested `type`/`physicalType` writes and readback, no dotted top-level entry, and failure/rollback when a patch value is not applied. The older C++ conversion contract mock was also updated to represent a boundary list and emulate nested `foamDictionary` entries.

## Files/components changed

- `src/backends/openfoam/solver_execution.cpp`: Foundation 14 `Time = <value>s` parsing.
- `src/backends/openfoam/solver_monitoring.h/.cpp`: distinct time-update count and observed latest time increment.
- `src/ui/solver_monitoring_widgets.h/.cpp`: timestep information in Simulation Progress.
- `src/app/main_window.cpp`: propagate parsed timestep information to the existing progress dock.
- `src/backends/openfoam/three_d_case_generator.cpp`: Foundation 14 list-aware patch-type updates and verification.
- `tests/solver_execution_tests.cpp`, `tests/solver_monitoring_tests.cpp`, `tests/three_d_case_generator_tests.cpp`, `tests/milestone5_conversion_script_mock_test.py` and `tests/milestone7_solver_monitoring_structure_test.py`: new/updated regression coverage.
- `tools/benchmark_solver_monitoring.cpp`: deterministic synthetic parser throughput benchmark; integrated as a CMake target.

M5/M6 source changes present in the supplied working baseline are retained. No solver equation, numerical scheme, `foamRun` process-control lifecycle, WSL staging policy, existing legacy 2D case workflow, CAD path or mesh algorithm was replaced as part of M7.

## Verification results

| Configuration | Build | CTest | Parser benchmark |
|---|---|---:|---:|
| GCC 14.2 Debug, GUI disabled | Passed | **33/33** | 400,000 lines; 21,661 lines/s; 1.54 MB/s |
| GCC 14.2 Release, GUI disabled | Passed | **33/33** | 400,000 lines; 77,854 lines/s; 5.55 MB/s |

Both benchmark runs retained 100,000 residual/continuity samples and observed 100,000 distinct time records across the repetitions, matching the parser's configured bounded histories. Benchmark inputs are synthetic OpenFOAM-like log lines. These figures measure parser throughput only; they are not CFD solver speed, numerical accuracy, or an OpenFOAM performance benchmark.

Additional checks:

- The M5 conversion shell mock passed, including patch mapping, source-mesh preservation, checkMesh quality-warning retention and rollback.
- The M7 source-integration structure test passed.
- `python3 -m py_compile` passed for the updated Python tests.
- `git diff --check` passed.

## Verification boundaries / items not claimed

- Qt Widgets GUI was disabled in the portable Linux builds. The new Qt label and existing monitoring docks have not been compiled or visually tested with the user's Windows MSVC 2022 / Qt 6.12 toolchain in this environment.
- OpenCASCADE C++ development libraries were not available here; the build warned that native CAD import was disabled. This is an environment limitation, not a claimed regression.
- The M5 conversion change was validated by portable mocked Foundation-style boundary-list tests, not by invoking a real Foundation 14 `foamDictionary` in this environment. Re-run conversion on the target Windows/WSL installation before treating the permanent patch change as target-machine accepted.
- The user's earlier real M6 `foamRun` test successfully passed preflight, launched `incompressibleFluid` and completed in WSL staging after the temporary patch correction. That run was a zero-flow/trivial initial state: reported residuals and continuity errors were zero and linear solvers performed zero iterations. It demonstrates process integration, not non-zero-flow physics validation or meaningful live-panel behavior.
- Real monitoring of changing residuals, non-zero continuity errors, inlet/outlet flow tables and force coefficients still needs a non-trivial target-machine case with corresponding OpenFOAM output/function objects.
- The known `checkMesh` determinant warning (72 cells below 0.001 for the user's test4 mesh) remains visible and is neither fixed nor suppressed by M7.

## Acceptance summary

M7's portable implementation and regression scope are complete. Native Windows GUI acceptance, the actual Foundation 14 patch-conversion readback, and live monitoring on a non-zero physical-flow case remain explicit target-machine acceptance gates. Do not describe those as passed until they have been run.
