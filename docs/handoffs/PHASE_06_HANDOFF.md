# Phase 6 handoff — CFD Workbench

**Checkpoint:** Phase 6 — Engineering Physics Configuration
**Application version:** `0.7.0`
**Git tag:** `v0.7.0-phase6`
**Baseline tag:** `v0.6.0-phase5`
**Repository root on the user's Windows machine:** `C:\CFDWorkbench`

## Resume in a new chat

1. Inspect `git status --short`, `git log -5 --oneline --decorate`, and `git tag --list 'v*'` before editing.
2. Read `docs/HANDOFF_CURRENT.md`, this handoff, `docs/PHASE_06_REPORT.md`, `docs/PHASE_06_VERIFICATION.md`, and `docs/OPENFOAM_PHYSICS_CONFIGURATION.md`.
3. Preserve Phases 0–6, all tags, existing modules, and the backend-neutral `IProcessBackend` architecture.
4. Do not claim native Windows GUI or Foundation 14 runtime validation until the target commands are actually run and their logs inspected.

## Scope completed

Phase 6 implements initial **incompressible Newtonian external-flow physics setup** for Foundation 14 `incompressibleFluid` cases. It does not add compressible flow, multiphase flow, a general material model editor, solver execution, residual monitoring or field visualization.

### Source map

- `src/backends/openfoam/physics_configuration.h/.cpp` — Qt-independent patch discovery, validation, turbulence initialization, dictionary/field generation, backup and rollback.
- `src/ui/physics_setup_dialog.h/.cpp` — Qt 6 Widgets configuration dialog.
- `src/app/main_window.h/.cpp` — Physics/Materials/Boundary Conditions actions and active-project case workflow.
- `tests/physics_configuration_tests.cpp` — 51 direct service contract checks.
- `tests/phase6_physics_configuration_structure_test.py` — source/UI/CMake/action/script integration check.
- `scripts/validate-phase6-physics.sh` — Foundation 14 `foamDictionary`, optional `checkMesh` validation.
- `scripts/verify-phase6.ps1` — delegates to existing Phase 0–5 Windows verification; optional Phase 6 WSL validation.

### Physics model and values

- Input density `rho` [kg/m3], dynamic viscosity `mu` [Pa s]; compute `nu=mu/rho` [m2/s]. The incompressible `p` field is kinematic pressure [m2/s2], not Pa. Density is retained in `physicalProperties` for traceability/future force reporting.
- Models: laminar; RAS standard `kEpsilon`; RAS `kOmegaSST`.
- RAS turbulence initialization uses `k=1.5(UI)^2`, `epsilon=Cmu^(3/4)k^(3/2)/L`, `omega=sqrt(k)/(Cmu^(1/4)L)`, `Cmu=0.09`.
- Writes `0/k`, `0/epsilon` or `0/omega`, `0/nut`; standard `nut`, `k`, `epsilon`, `omega` wall-function entries; turbulence `div(phi,...)` schemes and linear solvers.
- Writes/updates `constant/physicalProperties`, `constant/momentumTransport`, `0/U`, `0/p`, applicable RAS fields, `system/fvSchemes`, `system/fvSolution`, and mesh patch type definitions.
- Pressure reference `pRefCell/pRefValue` is applied within existing `SIMPLE` or `PIMPLE` control block.

### Boundary mapping

Patches are discovered using `constant/polyMesh/boundary`, or `system/blockMeshDict` before mesh generation. All names must be assigned exactly once, and the current patch list/type is re-read before apply to reject stale GUI selections.

| Role | Mesh patch type | U | p |
|---|---|---|---|
| Inlet | `patch` | `fixedValue` | `zeroGradient` |
| Outlet | `patch` | `pressureInletOutletVelocity` | `fixedValue` |
| Wall | `wall` | `noSlip` | `zeroGradient` |
| Symmetry | `symmetryPlane` | `symmetry` | `symmetry` |
| Empty | `empty` | `empty` | `empty` |
| Open | `patch` | `zeroGradient` | `zeroGradient` |

Existing `empty` patches cannot be reclassified. Use Empty only for front/back faces of a true 2D extruded mesh. Coupled/special processor, cyclic, cyclicAMI and wedge patches are rejected in this first editor. At least one velocity inlet and one pressure outlet are required; all inlet patches share one vector and all outlets share one kinematic pressure. No closed-cavity or per-patch independent values yet.

### File safety

Before replacing existing files, the service copies originals to `.cfdworkbench-backups/phase6-<timestamp>/`. It writes staged files using temporary paths and rename; if a later install fails, prior changes are restored on a best-effort basis. Symbolic-link case directories and destination files are rejected. Backups are retained after success.

## Verification state

Portable tests executed in the development container:

- GCC 14.2 Debug: 11/11 CTest; core 104/104; mesh 32/32; physics 51/51.
- GCC 14.2 Release: 11/11 CTest.
- GCC 14.2 Debug ASan+UBSan: 11/11 CTest.
- Clang 17 Debug: 11/11 CTest.
- Phase 6 source structure check and `bash -n` validation script syntax check passed.

Target environment from the user's handoff: Windows 11; VS 2022 Build Tools/MSVC v143 x64; Qt 6.12.0 MSVC x64 at `C:\Qt`; WSL2 Ubuntu 24.04; OpenFOAM Foundation 14 at `/opt/openfoam14`; Gmsh and ParaView already installed. Do not reinstall dependencies and do not use MinGW.

Not executed here: native Qt/MSVC GUI build/launch, real WSL Foundation 14 `foamDictionary`, `checkMesh`, `foamRun`, or a CFD benchmark. See `docs/PHASE_06_VERIFICATION.md` for exact target commands.

## Next phase — Phase 7 Solver Execution and Control

Start only after target Windows/WSL Phase 6 acceptance has been recorded. Use the existing `IProcessBackend`, `WslProcessRunner` and safe argv-based WSL execution. Implement launch/stop/process-state/errors, simulation time and restart semantics around `foamRun`. Do not rewrite OpenFOAM or introduce live residual charts (Phase 8) yet. Preserve Phase 0–6 as working baseline.
