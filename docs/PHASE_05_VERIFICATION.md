# Phase 5 — Verification Record

**Release:** `0.6.0`
**Git tag:** `v0.6.0-phase5`
**Verification scope:** portable C++ core, mesh readers, fixture-driven structural checks

## Result

> Phase 5 portable source verification passed. This is **not** a Windows GUI acceptance, real Gmsh/OpenFOAM conversion, solver validation or CFD benchmark report.

## Baseline verification

The supplied Phase 4 repository was inspected before edits. Its original `v0.5.0-phase4` tag pointed at `f01ea69`, the working tree was clean, and its existing Linux portable Debug build passed **7/7 CTest tests** before Phase 5 changes.

## Phase 5 test results

| Toolchain / configuration | Build | CTest result |
|---|---|---:|
| GCC 14.2 Debug | Passed | 9/9 passed |
| GCC 14.2 Release | Passed | 9/9 passed |
| GCC 14.2 Debug, AddressSanitizer + UndefinedBehaviorSanitizer | Passed | 9/9 passed |
| Clang 17 Debug | Passed | 9/9 passed |

The dedicated `cfdworkbench_mesh_io_tests` executable passed **32/32 checks**. Its fixtures exercise:

- Gmsh 2.2 ASCII 2D triangular mesh and physical names.
- Gmsh 4.1 block-based ASCII nodes/elements and entity-to-physical-group mapping.
- Gmsh 2.2 3D tetrahedron boundary surfaces.
- Explicit rejection of binary Gmsh input.
- OpenFOAM ASCII polyMesh `points`, `faces`, `owner`, `neighbour` and `boundary` parsing.
- Patch name/type/face-range assignment, cell/face/edge counts, bounds and edge lengths.
- Degenerate polygon and invalid-connectivity screening.
- Invalid/missing mesh input rejection.

The Phase 5 source-structure test reports **12/12 checks passed**. Existing Phase 0–4 contract, structure and analytical reference tests remain in the 9-test CTest set and passed in every configuration above. Both shell validation scripts passed `bash -n`, and `git diff --check` passed before the release commit.

## What this environment could not verify

The development container did not contain the target Windows/MSVC/Qt toolchain, WSL2, Gmsh executable or OpenFOAM Foundation 14 utilities. Therefore none of the following is claimed as passed:

- Windows 10/11 x64 MSVC 2022 v143 Debug/Release GUI build or Qt deployment.
- Qt application startup smoke test or visual inspection of the central viewport.
- Actual Gmsh executable discovery/launch from the Windows GUI.
- Actual import of the user's production Gmsh or OpenFOAM mesh through the GUI.
- Actual Foundation 14 `gmshToFoam` conversion or `checkMesh` execution.
- Solver readiness, numerical accuracy, or a CFD benchmark.

The local mesh statistics are screening diagnostics only. They do not calculate cell volume, skewness, non-orthogonality, aspect ratio, concavity or full topology validity. Use Foundation 14 `checkMesh` as the mesh-quality authority before running a solver.

## Target-machine acceptance commands

From PowerShell in the repository root on the configured Windows machine:

```powershell
.\scripts\verify-phase5.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch
```

Then test both Gmsh import formats, an actual 3D mesh, patch selection/highlighting and an actual OpenFOAM `constant/polyMesh` import. For a real conversion plus quality check:

```powershell
.\scripts\verify-phase5.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateGmshConversion `
  -GmshMeshPath "C:\path\to\mesh.msh" `
  -CaseDirectory "C:\path\to\OpenFOAMCase"
```

Inspect the `gmshToFoam` and `checkMesh` output and compare generated patch names against the case's `0/` boundary field files. Conversion does not edit those field dictionaries.

## Reproducibility

Portable test presets:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release --output-on-failure
```

Sanitizer and Clang builds were configured separately using GCC 14.2 with `-fsanitize=address,undefined -fno-omit-frame-pointer` and Clang 17 respectively; their `build/linux-core-asan` and `build/linux-core-clang` directories are intentionally excluded from the source ZIP.
