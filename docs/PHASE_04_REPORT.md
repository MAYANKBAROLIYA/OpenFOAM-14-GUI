# Phase 4 completion report — OpenFOAM case generator

**Application version:** `0.5.0`
**Intended checkpoint tag:** `v0.5.0-phase4`
**Scope:** Generate an initial OpenFOAM Foundation 14 laminar incompressible channel case from GUI settings and provide structural / solver-side validation workflows.

## Implemented

- Qt-independent `OpenFoamCaseGenerator` with a typed configuration model.
- Velocity-inlet / pressure-outlet and pressure-driven channel boundary modes.
- Steady `steadyState` and transient implicit `Euler` time schemes.
- Generation of `0/U`, `0/p`, `constant/physicalProperties`, `constant/momentumTransport`, `system/controlDict`, `system/fvSchemes`, `system/fvSolution`, and `system/blockMeshDict`.
- A guarded generation marker, refusal to overwrite unmanaged non-empty directories, per-file temporary/replace writes, and preservation of unrelated results when regenerating an owned case.
- Local structural validator for file headers, delimiter balance, expected solver/model keys and patch-name consistency.
- Qt case-generator dialog and Main Window action, enabled when a project is active.
- Standalone C++ reference-case generator tool.
- Example `examples/PoiseuilleChannel` Foundation 14 case, analytical CSV and `Allrun` / `Allclean` helpers.
- Python utility for comparing a CFD-exported y/Ux CSV against plane-Poiseuille analytical flow.
- WSL validation script using `foamDictionary`, `blockMesh`, `checkMesh`, and optional `foamRun`.
- Windows `verify-phase4.ps1`, current handoff, dedicated Phase 4 handoff, case-generation guide and release notes.

## Portable tests

**Core executable:** 104/104 C++ contract checks passed in the final portable run. Coverage includes Phase 0–3 core behaviours and Phase 4 case generation, steady/transient dictionary variants, pressure/velocity boundary conditions, analytical Poiseuille values, invalid inputs, non-finite values and refusal to overwrite unmanaged data.

**CTest targets:** seven portable targets are configured: the core contract executable; Phase 1, 2 and 3 structure checks; Phase 4 generator structure; reference case structure; and analytical profile comparison.

The analytical reference calculation gives:

- Mean/bulk velocity: `0.1 m/s`.
- Maximum centreline velocity: `0.15 m/s`.
- Hydraulic-diameter Reynolds number: `400`.
- Reference profile samples: `201`.
- CSV trapezoidal mean estimate: `0.0999975 m/s` (0.0025% below the exact analytical mean due to finite sampling).
- Profile relative L2 error against the closed-form profile: below the configured `1e-7` threshold.

These values validate the formula and comparison utility only. The analytical CSV is not solver output.

## Validation status and explicit limits

**Windows acceptance pending:** the native Qt/MSVC application launch and WSL/OpenFOAM integration must still be exercised on the target Windows machine.

| Validation layer | Status |
|---|---|
| GCC 14.2 Debug build | Passed; 7/7 CTest targets |
| GCC 14.2 Release build | Passed; 7/7 CTest targets |
| GCC 14.2 ASan + UBSan Debug | Passed; 7/7 CTest targets |
| Clang 17 Debug build | Passed; 7/7 CTest targets |
| C++ contract executable | 104/104 checks passed in Debug and Release |
| Reference-case CLI generation | Passed; generated 8 dictionary/field files and self-validated structure |
| Python syntax checks | Passed (`py_compile` for scripts and structural tests) |
| Shell syntax checks | Passed (`bash -n` for OpenFOAM validator and example Allrun/Allclean) |
| Source / example structural checks | Passed in each 7-target CTest matrix |
| Git whitespace check | Passed (`git diff --check`) |
| Native Windows Qt/MSVC GUI build and launch | **Pending on user's Windows machine** |
| WSL `foamDictionary` parsing | **Not run in this environment** |
| OpenFOAM `blockMesh` and `checkMesh` | **Not run in this environment** |
| Actual `foamRun` simulation | **Not run in this environment** |
| CFD benchmark versus analytical solution / Fluent | **Not yet validated** |

The current environment does not contain MSVC, the Qt 6.12 MSVC Widgets kit, `wsl.exe`, `foamDictionary`, `blockMesh`, or `foamRun`. The generated dictionaries were inspected and passed local structural checks, but cannot be described as validated by the Foundation 14 parser until the WSL script succeeds.

## Run on the target Windows installation

From `C:\CFDWorkbench` in PowerShell:

```powershell
.\scripts\verify-phase4.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch `
  -ValidateExample
```

This builds/tests Debug and Release, deploys the application, performs the WSL/OpenFOAM preflight and runs the Foundation 14 `foamDictionary`, `blockMesh` and `checkMesh` validation for the example. Add `-RunSolver` only to execute the case to its configured end time; this can take time and writes result directories/logs.

For a solver benchmark, export a computed centreline velocity profile as CSV with columns `y_m` and `Ux_m_per_s`, then run:

```bash
python3 scripts/compare_poiseuille.py <exported-cfd-profile.csv> \
  --height 0.02 --nu 1e-5 --delta-pressure 0.06 --length 2.0
```

Choose a sample plane away from the entrance and exit regions. Record convergence, mesh, sample plane and errors; do not use the supplied analytical CSV as CFD data.

## Known limitations

- Only a 2D laminar incompressible channel is configurable in this phase.
- Mesh generation is represented by a valid `blockMeshDict`; execution and mesh import/patch display are Phase 5.
- No automatic residual controls, turbulence, compressibility, materials beyond constant kinematic viscosity or general patch editor.
- `validateGeneratedCase()` checks local structure and expected tokens, not full OpenFOAM grammar/semantics.
- The UI code has not been compiled with the user's Qt/MSVC kit in this execution environment.

## Handoff

Phase 0–3 remain in the same source tree and tags. Phase 4 adds case generation independently of the process runner. Read `docs/handoffs/PHASE_04_HANDOFF.md` or `docs/HANDOFF_CURRENT.md` before the next chat. Next is Phase 5 — geometry and mesh integration. Do not start Phase 5 until the user has run the Windows verification and Foundation 14 parser/mesh checks, or clearly carry those acceptance items forward.
