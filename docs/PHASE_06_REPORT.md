# Phase 6 — Engineering Physics Configuration Report

**Application version:** `0.7.0`
**Release checkpoint:** `v0.7.0-phase6`
**Scope:** Foundation 14 incompressible Newtonian physics setup, laminar/RAS model selection, patch-based boundary conditions, initial fields and pressure reference values.

## 1. Implemented

### Physics configuration service

- Added `src/backends/openfoam/physics_configuration.h/.cpp`, a Qt-independent C++17 service linked into `cfdworkbench_core`.
- Restricts configuration to Foundation 14 cases using the `incompressibleFluid` module and requires the existing `controlDict`, `fvSchemes` and `fvSolution` files.
- Validates finite positive density and dynamic viscosity, derives `nu = mu/rho`, validates velocity/pressure values and turbulence inputs, and rejects unsupported models.
- Supports laminar, RAS `kEpsilon`, and RAS `kOmegaSST` using Foundation 14's `constant/momentumTransport` syntax.
- Derives `k`, `epsilon` and `omega` initial/inlet values from inlet speed, turbulence intensity and length scale.
- Discovers the actual case patch names from `constant/polyMesh/boundary`, or `system/blockMeshDict` before mesh generation. It checks every configured patch against the current mesh patch name/type list before writing.
- Supports uniform velocity inlet, pressure outlet, no-slip wall, symmetry, empty and open/zero-gradient roles. It writes boundary values for U/p and, for RAS, k/epsilon-or-omega/nut.
- Promotes assigned OpenFOAM mesh patch types in `constant/polyMesh/boundary` and/or `system/blockMeshDict`, including `wall`, `symmetryPlane` and `empty`.
- Adds RAS convection schemes and linear-solver entries, and writes pressure reference cell/value in the existing SIMPLE or PIMPLE subdictionary.
- Backs up overwritten files under `.cfdworkbench-backups/phase6-<timestamp>/`; writes through temporary files/rename and performs best-effort rollback if a later write fails. Symbolic-link paths and unsupported coupled patch types are rejected.

### Qt setup dialog and application workflow

- Added `src/ui/physics_setup_dialog.*` with object-named controls for fluid density, dynamic viscosity, turbulence model, patch role table, inlet velocity, initial velocity, outlet/initial kinematic pressure, pressure reference cell/value, turbulence intensity and length scale.
- Wired the Simulation Setup toolbar action and Physics, Materials and Boundary Conditions menu entries to the same functional workflow.
- The active project's default `<project>/case/OpenFOAM14` is offered as the initial case path. When an OpenFOAM polyMesh is currently imported, its parent case directory is preferred.
- On Apply, the UI validates the configuration, invokes the service, logs derived values and backup location, and shows the configured case in the Properties panel when a physics node is selected.
- Physics menu actions are disabled until a project is open. Applied dictionaries persist in the OpenFOAM case; the GUI summary is session-scoped.

### Validation scripts and documentation

- `scripts/validate-phase6-physics.sh` sources the existing Foundation 14 environment, verifies the `incompressibleFluid`/viscosity/model entries with `foamDictionary`, parses U/p and RAS field/scheme entries, and optionally runs `checkMesh`.
- `scripts/verify-phase6.ps1` delegates to the existing Phase 5 → Phase 4 → Phase 3 Windows verification chain, with optional WSL physics dictionary validation and `checkMesh`.
- Added `docs/OPENFOAM_PHYSICS_CONFIGURATION.md`, Phase 6 report/verification/handoff and a Phase 6 CTest source-structure contract.

## 2. Scope boundaries

Phase 6 is an initial incompressible external-flow setup, not a general-purpose material/BC editor. All inlet patches share one uniform inlet velocity; all outlet patches share one uniform kinematic pressure. Moving walls, closed cavities with no inlet/outlet, mass-flow and pressure inlet types, per-patch custom values, cyclic/processor/wedge patches, compressible flow, multiphase flow, rotating frames and advanced rheology are not included. Density is entered and retained in the property dictionary; the incompressible case uses kinematic viscosity `nu` and kinematic pressure `p`.

The UI writes initial fields and dictionaries but does not start a solver. `foamDictionary` and `checkMesh` are external acceptance checks, and solver execution remains Phase 7. No CFD benchmark is claimed for Phase 6.

## 3. Source locations

- `src/backends/openfoam/physics_configuration.h/.cpp` — patch discovery, validation, turbulence derivation, Foundation 14 dictionary/field writing and backup/rollback.
- `src/ui/physics_setup_dialog.h/.cpp` — Qt 6 Widgets physics and boundary configuration dialog.
- `src/app/main_window.h/.cpp` — project-aware actions, case selection, service invocation, console/properties output.
- `tests/physics_configuration_tests.cpp` — service contract tests covering values, all three models, patch mapping, boundary field output, stale/unassigned/unsupported patches, backup and invalid configurations.
- `tests/phase6_physics_configuration_structure_test.py` — CMake/UI/action/script integration checks.
- `scripts/validate-phase6-physics.sh`, `scripts/verify-phase6.ps1` — Foundation 14 and Windows verification entry points.

## 4. Verification performed in this development environment

See [`PHASE_06_VERIFICATION.md`](PHASE_06_VERIFICATION.md) for exact matrix results. Portable C++ Debug/Release/sanitizer/Clang builds test the Qt-independent service and all earlier core contracts. This environment does not have the target Windows Qt 6.12/MSVC SDK, Windows, WSL2 or OpenFOAM Foundation 14. Therefore the native GUI build/startup, Foundation 14 `foamDictionary`, `checkMesh`, and solver-level behaviour are not represented as passed.

## 5. Next phase

Phase 7 is solver execution and control: launch/stop `foamRun` from the configured case, capture stdout/stderr, monitor process state and failures, and support safe restart. Phase 7 should begin only after the target Windows/WSL Phase 6 acceptance commands are executed and their logs inspected.
