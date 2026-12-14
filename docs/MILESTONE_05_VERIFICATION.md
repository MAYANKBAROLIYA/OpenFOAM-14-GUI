# CFD Workbench — Milestone 5 Verification Record

**Checkpoint:** Milestones 0–5 cumulative source
**Application version:** `0.8.0`
**Scope:** portable core build, generated-case contracts, script simulation tests, regression matrix and package preparation.

## Test matrix

| Configuration | Build | CTest |
|---|---|---:|
| GCC 14.2 Debug | Passed | **30/30** |
| GCC 14.2 Release | Passed | **30/30** |
| Clang 17 Debug | Passed | **30/30** |
| GCC ASan + UBSan Debug | Passed | **30/30** |

Direct M5 contract executable: **56/56 passed** under GCC Debug, GCC Release, Clang 17 Debug and GCC ASan + UBSan Debug.

Independent CAD Python OCP fixture validation: **5/5 passed** as part of the full CTest matrix.


## Cumulative archive verification

The committed M0–M5 ZIP was extracted into a fresh directory. The extracted repository reported the expected `milestone-5-3d-openfoam-case-generation` branch and M5 tag, a clean tracked working tree, and all M0–M5 milestone tags. `git fsck --full` completed without repository errors (Git reports dangling objects/tags left by earlier amended checkpoint work). From the extracted source, a fresh GCC 14.2 Debug configure/build passed and CTest passed **30/30**; a separate fresh GCC 14.2 Release configure/build also passed and CTest passed **30/30**. The extracted Debug and Release M5 direct contract executables each reported **56/56**.

## Milestone 5 coverage

- Exact M4 mesh signature, physical region/patch mapping and model-assignment preflight.
- Density/dynamic/kinematic viscosity consistency and Foundation 14 `physicalProperties` output.
- `incompressibleFluid` controlDict selection, steady SIMPLE and transient PIMPLE/Euler dictionaries.
- Laminar and RAS `kEpsilon` / `kOmegaSST` dictionaries and matching initialized turbulence fields.
- `0/U`, kinematic `0/p`, patch-specific fields and patch/zone manifests.
- Supported first-order 3D cell and surface element families; unsupported high-order/ambiguous physical membership rejection.
- Generated-case marker, staging/commit safety, source-mesh copy and structural dictionary validation.
- Gmsh MSH 2.2 conversion script syntax and mocked command flow; physical-name retention, `cellZones`, patch-type mapping, successful conversion and rollback following simulated `checkMesh` failure.
- Regression protection for earlier M0–M4 and Phase 0–7 behavior, including legacy 2D case generation.

## Foundation 14 dictionary conventions checked

The generated case uses the Foundation 14 `incompressibleFluid` modular solver convention. `controlDict` contains `solver incompressibleFluid`; the solver application is launched as `foamRun`. `physicalProperties` declares `viscosityModel constant` and kinematic `nu`. RAS `momentumTransport` declares the selected turbulence model and `viscosityModel Newtonian`. These details were checked against the Foundation 14 user guide/reference case files, not inferred from OpenFOAM.com/OpenCFD syntax. References:

- Foundation 14 User Guide, incompressible-fluid tutorial/reference case: https://doc.cfd.direct/openfoam/user-guide-v14/backwardstep
- Foundation 14 `foamRun` modular-solver usage and solver selection: https://doc.cfd.direct/openfoam/user-guide-v14/solvers
- Foundation source for `gmshToFoam` mesh-node reading and physical-group to patch/cell-zone handling: https://github.com/OpenFOAM/OpenFOAM-14/blob/master/applications/utilities/mesh/conversion/gmshToFoam/gmshToFoam.C

Foundation source inspection shows the reader expects the legacy flat MSH 2.x node/element layout and uses physical names when creating patches and cell zones. M5 therefore exports a staged MSH 2.2 ASCII file before calling `gmshToFoam`. The original MSH 4.1 source remains untouched.

## Verification interpretation

The tests establish portable compile and contract correctness, not real OpenFOAM interoperability. In particular, the conversion helper is exercised in a mocked environment and the generated text dictionaries are structurally validated. No actual `foamDictionary`, `gmshToFoam`, or `checkMesh` command was executed in this environment.

## Not executed in this environment

| Acceptance item | Status |
|---|---|
| Native Windows MSVC/Qt GUI build and launch | Not run — Windows/MSVC and Qt SDK unavailable |
| Native C++ OpenCASCADE-enabled build | Not run — OCCT development SDK unavailable |
| Actual Gmsh MSH 4.1 → MSH 2.2 conversion | Not run — Gmsh executable unavailable |
| Foundation 14 `gmshToFoam` | Not run — WSL/FOAM unavailable |
| Foundation 14 `foamDictionary` parsing | Not run — WSL/FOAM unavailable |
| Foundation 14 `checkMesh` | Not run — WSL/FOAM unavailable |
| 3D CFD run / duct analytical comparison | Not run |

## Required target-machine acceptance

Before accepting M5 as operational on the user's Windows/WSL workstation:

1. Build and launch the native application using the existing Windows 11/MSVC 2022/Qt 6.12 environment.
2. Complete M3 actual Gmsh rectangular-duct meshing and inspect `fluid`, `inlet`, `outlet`, `walls` groups.
3. Open M4 model setup, validate material/zone/patch entries, save and reopen the project.
4. Generate a laminar 3D Foundation 14 case and inspect all generated files.
5. Use the conversion action. Confirm Gmsh exports ASCII MSH 2.2, `gmshToFoam` creates named patches and cellZones, configured patch types match the M4 model, and `checkMesh` passes. Save the complete output.
6. Use `foamDictionary` against the generated dictionaries and compare `nu`, turbulence and solver settings with the saved Workbench model.
7. Only then proceed to a real laminar solver run as the first M6 acceptance test.

Do not report native/WSL acceptance as complete until this procedure succeeds on the target machine.
