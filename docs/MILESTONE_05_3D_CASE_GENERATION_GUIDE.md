# Milestone 5 — 3D Foundation 14 Case Generation Guide

This guide covers the new 3D workflow. It does not replace the existing 2D channel case generator.

## Prerequisites

Use the existing Windows 11/MSVC 2022/Qt 6.12 setup and WSL2 Ubuntu 24.04/OpenFOAM Foundation 14 installation from the previous handoff. The user's prior report says Gmsh and OpenFOAM Foundation 14 are already installed; do not reinstall them. WSL OpenFOAM setup is expected at `/opt/openfoam14/etc/bashrc`.

The case conversion action requires `gmsh`, `gmshToFoam`, `foamDictionary`, and `checkMesh` to be available after Foundation 14 environment setup inside WSL.

## 1. Build in a separate validation directory

Do not overwrite the existing project workspace. Extract the cumulative M0–M5 ZIP into a new directory such as `C:\CFDWorkbench_M5_validation`.

From PowerShell in the extracted repository, use the existing preset and your installed compatible OCCT SDK path:

```powershell
cmake --preset windows-msvc2022 `
  -DCFDWORKBENCH_QT_ROOT="C:/Qt/6.12.0/msvc2022_64" `
  -DOpenCASCADE_DIR="C:/path/to/occt/cmake" `
  -DCFDWORKBENCH_OCCT_BIN_DIR="C:/path/to/occt/bin"
cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug --output-on-failure
cmake --build --preset windows-release --parallel 4
ctest --preset windows-release --output-on-failure
```

Use the already installed OCCT package location in place of the example path. CMake must detect the intended Qt/MSVC toolchain; do not use MinGW.

## 2. Complete M3 mesh acceptance first

1. Open CFD Workbench and create/open a `.cfdw` project.
2. Import/construct a 3D rectangular duct and generate a volume mesh using the M3 Gmsh workflow.
3. Define and verify one physical fluid volume region `fluid` and the four boundary groups `inlet`, `outlet`, `walls` (with the duct wall surfaces grouped under `walls`).
4. Inspect the reconstructed 3D mesh and patch coverage in the Workbench.
5. Save, close and reopen the project. Confirm geometry and mesh assets return.
6. Convert/check the mesh using the M3 acceptance route if still required. Do not assume M3 is accepted merely because the M5 generator can parse an MSH fixture.

M3's target machine Gmsh generation, Foundation `gmshToFoam` and `checkMesh` remain outstanding until a real target-machine run succeeds.

## 3. Configure Milestone 4 engineering physics

Open the Physics / Engineering Model Setup action for the loaded 3D mesh.

For the first acceptance, use one Newtonian fluid, set the actual test fluid's density `rho` [kg/m³] and dynamic viscosity `mu` [Pa·s], and check the derived kinematic viscosity `nu = mu/rho` [m²/s]. Assign every physical volume region to Fluid. Configure each exact patch name:

- `inlet`: velocity inlet with the intended three-component velocity.
- `outlet`: pressure outlet (kinematic pressure reference consistent with the model).
- `walls`: no-slip wall.

Set initial velocity and kinematic pressure. Start with laminar flow. Save the project, close and reopen it, and confirm the model remains bound to the exact mesh signature and patch names.

Only configure RAS after the laminar path is accepted. For RAS, verify the chosen turbulence model, turbulence intensity and length scale against the intended physical problem.

## 4. Generate the 3D case (Milestone 5)

Use **Solution → Generate 3D OpenFOAM Case** for a loaded 3D mesh. The dialog shows a read-only summary of the current M4 model. Choose an output case path under the project folder, a case name, and:

- **Steady:** `steadyState` discretization with SIMPLE; `endTime` is the configured iteration limit.
- **Transient:** Euler time discretization with PIMPLE; set physical `deltaT`, end time and write interval.

For first acceptance, choose laminar, steady, conservative controls and a modest mesh. Generate the case. The original source MSH remains copied to `constant/geometry/source.msh`; generation should not rewrite the project's original mesh. Inspect the generated files:

- `system/controlDict`, `system/fvSchemes`, `system/fvSolution`
- `constant/physicalProperties`, `constant/momentumTransport`
- `0/U`, `0/p`
- `system/cfdw-model.properties`
- `system/cfdw-patch-types.tsv`, `system/cfdw-cell-zones.tsv`
- `system/cfdw-convert-gmsh-to-foam.sh`
- `.cfdworkbench-generated`

`controlDict` must select `solver incompressibleFluid`. The Foundation 14 command used to run the solver is `foamRun`. `physicalProperties` must contain `viscosityModel constant` and kinematic `nu = mu/rho` (no `rho` entry); the Workbench metadata records the original `rho` and dynamic `mu`. RAS `momentumTransport` should include the selected RAS model and the Newtonian viscosity model.

## 5. Convert the source mesh and run checkMesh

With WSL/Foundation 14 detected in the application, choose the 3D Gmsh mesh conversion action for the generated case. The M5 helper:

1. Confirms Gmsh/Foundation utilities are available.
2. Uses Gmsh to export a **separate** ASCII MSH 2.2 file from `constant/geometry/source.msh`.
3. Verifies MSH version 2.2, ASCII encoding and physical names.
4. Runs Foundation 14 `gmshToFoam` against that staged MSH 2.2 file.
5. Applies patch types from the saved M4 patch manifest.
6. Verifies `constant/polyMesh/cellZones` and runs `checkMesh`.
7. Restores a previous `constant/polyMesh` if conversion or mesh validation fails.

The native MSH 4.1 project source is not converted in place. Foundation 14's `gmshToFoam` parser is based on the older flat MSH 2.x record layout, hence the staged export is required.

Capture the entire output. Verify exact patch names and types, expected cell zones, zero fatal `checkMesh` errors, and all quality warnings. A successful `checkMesh` does not by itself prove that the physical setup, mesh resolution or CFD solution is correct.

## 6. Validate generated dictionaries

Use Foundation 14's `foamDictionary` to read back important entries from `controlDict`, `physicalProperties`, `momentumTransport`, `fvSchemes` and `fvSolution`. Check that values match the M4 model and selected steady/transient mode. Do not run a simulation until case parsing and `checkMesh` are accepted.

## 7. RAS branch acceptance

After steady laminar validation, configure `kEpsilon` and `kOmegaSST` separately on test copies. Confirm that the expected fields (`k`, `epsilon` or `omega`, and `nut`) exist and that the no-slip wall functions are appropriate for the mesh and turbulence-model use. These dictionaries have portable structural tests, but real Foundation 14 parsing and solver runs have not been carried out in the delivery environment.

## 8. What M5 does not do

M5 creates case dictionaries/fields and performs a transactional mesh-conversion workflow gated by `checkMesh`. It does not claim to run/validate the 3D solver, compare to a duct analytical solution, provide a RANS validation study, add mesh inflation, support multi-region/multiphase/compressible physics, or replace the legacy 2D generator. Those real-case tests are the next stage. Do not use this delivery as validated engineering analysis until the target-machine tests and CFD benchmarks pass.
