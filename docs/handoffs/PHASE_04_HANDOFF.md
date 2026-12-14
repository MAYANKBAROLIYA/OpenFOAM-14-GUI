# Phase 4 handoff — CFD Workbench

**Current checkpoint: Phase 4**
**Application version:** `0.5.0`
**Git tag:** `v0.5.0-phase4`
**Windows project root:** `C:\CFDWorkbench`

## Resume instructions for a new chat

1. Inspect `git status --short` and `git log -5 --oneline --decorate` before changing files.
2. Read `docs/HANDOFF_CURRENT.md`, `docs/PHASE_04_REPORT.md`, `docs/OPENFOAM_CASE_GENERATION.md`, and this file.
3. Preserve the existing Phase 0–4 code and tags. Do not recreate the repository or rewrite earlier working modules.
4. Do not claim Windows or OpenFOAM runtime validation until the user runs the relevant commands in their Windows/WSL installation.

## User environment (from their supplied handoff)

- Windows 11, target Windows 10/11 x64.
- Visual Studio 2022 Build Tools 17.14.45; MSVC 19.44.35230 x64 / v143.
- Qt 6.12.0 MSVC 2022 64-bit under `C:\Qt`; Qt Creator 20.0.2.
- CMake 3.30.5 in Qt Creator; system CMake previously showed 4.5.0-rc3; prefer a stable CMake release.
- Ninja 1.12.1; Git 2.56.0.
- WSL2 distribution `Ubuntu-24.04`, Ubuntu 24.04.5 LTS.
- OpenFOAM Foundation 14 at `/opt/openfoam14`; source `/opt/openfoam14/etc/bashrc`; expected `WM_PROJECT_VERSION=14` and `foamRun` under `/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun`.
- Gmsh and ParaView are already installed. **Do not reinstall WSL, Ubuntu, OpenFOAM, Gmsh or ParaView. Do not use MinGW.**

## Architecture to preserve

- Native Windows desktop application: C++17, Qt 6 Widgets, MSVC 2022 x64, CMake.
- Keep GUI, `ProjectStore`, backend-neutral execution interface, OpenFOAM/WSL adapter, case generator, future mesh/monitoring/visualization services separate.
- `src/backends/common/process_backend.h` remains the future backend boundary (`BackendCommand`, `IProcessBackend`).
- OpenFOAM-specific code stays in `src/backends/openfoam`.
- The initial backend is OpenFOAM Foundation 14 in Ubuntu 24.04 through WSL2 and `wsl.exe`.
- VTK/Qt is the planned embedded visualization technology; Gmsh is the planned geometry/mesher integration; ParaView is optional standalone post-processing.
- The CFD project remains separate from the user's FEM Workbench.

## Completed source phases

- Phase 0: CMake/C++/Qt foundation and MSVC x64 presets. Report `docs/PHASE_00_REPORT.md`.
- Phase 1: Qt Main Window, menus, toolbar, tree, viewport placeholder, properties and dockable output panels. Report `docs/PHASE_01_REPORT.md`.
- Phase 2: Qt-independent project create/open/save, `.cfdw`, directory structure, recent projects, autosave and recovery. See `docs/PROJECT_FORMAT.md` and Phase 2 report.
- Phase 3: backend-neutral process interface, WSL UTF-16/UTF-8 parsing, Ubuntu/OpenFOAM detection helpers, path conversion, safe argv construction, Qt `QProcess` WSL runner and OpenFOAM dock. See `docs/OPENFOAM_INTEGRATION.md`.
- Phase 4: case generator service, GUI dialog, Foundation 14 dictionary output, generated Poiseuille example, analytic CSV compare utility, WSL `foamDictionary` / `blockMesh` / `checkMesh` validation script.

## Phase 4 implementation locations

- `src/backends/openfoam/case_generator.h/.cpp`: typed config, validation, dictionary generation and structural checks.
- `src/ui/case_generator_dialog.h/.cpp`: case settings dialog.
- `src/app/main_window.cpp/.h`: Generate OpenFOAM Case action; active project required; default path `<project>/case/OpenFOAM14`.
- `tools/generate_poiseuille_reference.cpp`: CLI helper to regenerate the example case.
- `examples/PoiseuilleChannel/`: Foundation 14 case dictionaries and analytical reference CSV.
- `scripts/compare_poiseuille.py`: compares an exported CFD centreline profile CSV (`y_m`, `Ux_m_per_s`) to plane-Poiseuille theory.
- `scripts/validate-openfoam-case.sh`: sources Foundation 14 environment, queries dictionaries with `foamDictionary`, runs `blockMesh`, `checkMesh`, optionally `foamRun`.
- `scripts/verify-phase4.ps1`: Windows build/CTest/deploy/launch and optional WSL case validation orchestration.
- `tests/core_tests.cpp`: Phase 4 C++ contract checks.
- `tests/phase4_case_generator_structure_test.py` and `tests/phase4_example_case_test.py`: source and generated-example checks.

## Generated case scope

Only 2D laminar incompressible channel flow is supported. Generated files:

```text
0/U
0/p
constant/physicalProperties
constant/momentumTransport
system/blockMeshDict
system/controlDict
system/fvSchemes
system/fvSolution
```

Foundation 14 selections: `solver incompressibleFluid;`, constant kinematic `nu` in `physicalProperties`, `simulationType laminar;`, `steadyState` or `Euler` ddt scheme, PIMPLE settings. Boundary modes are velocity-inlet/pressure-outlet or pressure-driven. The local validator checks headers, balanced delimiters, expected entries and patch correspondence. It is not a full Foundation 14 parser.

The generator uses a `.cfdworkbench-generated` marker. It refuses to overwrite an unmanaged non-empty directory and preserves unrelated result files on regeneration of its own case.

## Analytical reference case — not CFD validation

`examples/PoiseuilleChannel` uses L=2m, H=0.02m, thickness 0.001m, mesh 400×40×1, nu=1e-5 m²/s, inlet kinematic pressure 0.06m²/s² and outlet 0. The fully developed analytical formula gives `Ubulk=0.1m/s`, `Umax=0.15m/s`, `Re_Dh=400`. The file `reference_profile.csv` contains analytical values (201 points), **not solver results**. Its trapezoidal bulk velocity is 0.0999975 m/s (0.0025% finite-sampling error) versus the exact 0.1 m/s; peak velocity is 0.15 m/s and sampled profile L2 error is below 1e-7. CTest verifies formula and comparator script behavior. No CFD run/benchmark is claimed until the WSL validation script and an actual `foamRun` complete and a profile exported from the CFD result is compared.

## Actual verification state

The final portable matrix passed: GCC 14.2 Debug 7/7 CTest; GCC 14.2 Release 7/7; GCC 14.2 ASan+UBSan Debug 7/7; and Clang 17 Debug 7/7. The direct C++ contract executable reports 104/104 checks in Debug and Release. The C++ reference-case CLI generated 8 dictionary/field files; the example structure check and analytical profile comparator passed. These are portable core/structural/analytical checks only, not OpenFOAM parser or solver validation.

These items remain pending in this environment:

- Native Windows MSVC/Qt 6.12 GUI build and startup smoke test.
- GUI-driven project creation plus Generate OpenFOAM Case action.
- Real WSL `foamDictionary` parse.
- Real `blockMesh` and `checkMesh` on Ubuntu WSL2.
- Actual `foamRun` completion and solver log review.
- Exported CFD centreline profile and quantified comparison to analytical Poiseuille solution.

Do not mark benchmark validated until the above solver-level steps are run and documented.

## Portable build and test commands

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release --output-on-failure
```

On Windows, use PowerShell from `C:\CFDWorkbench`:

```powershell
.\scripts\verify-phase4.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -Launch `
  -ValidateExample
```

Only add `-RunSolver` when ready to execute the full simulation to `endTime`.

## Next phase — Phase 5

Geometry and mesh integration: import supported geometry/mesh types, call Gmsh where appropriate, execute/import `blockMesh`, parse OpenFOAM mesh/boundary patches, report mesh statistics/quality and display the mesh in the viewport. Preserve Phase 0–4 code. Do not begin with VTK field rendering; first prove mesh import and patch identification. Run tests before and after each addition and create a new handoff at phase completion.
