# Milestone 2 — Verification Report

**Checkpoint:** `milestone-2-cad-geometry`  
**Application version:** 0.8.0  
**Verification date:** 22 November 2026

## 1. Portable build and test matrix

The portable C++ build intentionally disables the Qt GUI and the native OCCT C++ adapter because the corresponding SDKs are not installed in this environment. The default CMake configuration still probes for OCCT and reports that native import is disabled if it is not found.

| Configuration | Build | CTest |
|---|---|---:|
| GCC 14.2 Debug (`linux-core-validation`) | Passed | 23/23 passed |
| GCC 14.2 Release (`linux-core-release`) | Passed | 23/23 passed |
| GCC 14.2 Debug + AddressSanitizer + UndefinedBehaviorSanitizer | Passed | 23/23 passed |
| Clang 17 Debug | Passed | 23/23 passed |

The suite includes all retained Phase 0–9 structure checks, Milestone 0 and Milestone 1 regression checks, CAD architecture checks, C++ core contracts, mesh/physics/solver/monitoring/visualization contracts and solver process-control coverage. In this environment `CFDWORKBENCH_WITH_OCCT=0`, so the C++ CAD contract executable exercises its OCCT-disabled path (16 checks); the OCCT-enabled C++ fixture branch is not claimed as compiled or executed.

## 2. CAD architecture and fixture verification

| Check | Result |
|---|---:|
| CAD architecture source-contract checks | 30/30 passed |
| OCCT-disabled C++ CAD contract path | 16/16 passed |
| Independent Python OCP fixture validation | 5/5 passed |
| `git diff --check` | Passed |

Python OCP version: `7.9.3.1`.

| Fixture | Bodies | Solids | Faces | Edges | Display triangles |
|---|---:|---:|---:|---:|---:|
| `cad_unit_box.step` | 1 | 1 | 6 | 12 | 12 |
| `cad_unit_box.iges` | 6 connected surface components | 0 | 6 | 24 | 12 |
| `cad_unit_box.brep` | 1 | 1 | 6 | 12 | 12 |
| `cad_unit_box.stl` | 1 connected surface component | 0 | 12 | 18 | 12 |
| `cad_two_solids.brep` | 2 | 2 | 12 | 24 | 24 |

The independent OCP script also verifies that the BREP checker reports each fixture valid, display tessellation contains finite nodes, and each topological edge has a curve or polygon representation suitable for generating a display polyline.

The IGES fixture deliberately contains six disconnected face entities. The expected body count is six connected surface components, not one compound-wide synthetic body. The two-solid BREP fixture verifies that multiple actual solids remain distinct bodies.

## 3. What these tests do and do not establish

**Established:** portable core compilation and tests; source-level architectural contracts; fixture validity and tessellation through the separate Python OCP 7.9 runtime; body-component expectations for the supplied fixture shapes.

**Not established:** compilation of `CFDWORKBENCH_WITH_OCCT=1` C++; native MSVC/Qt GUI build; DLL deployment on Windows; actual viewport runtime, visual rendering, picking and selection; project save/reopen inside the GUI with OCCT enabled; large-assembly performance; geometry repair; stable topology identity through CAD edits.

No native Windows acceptance is claimed. No CFD simulation benchmark is part of Milestone 2.

## 4. Native Windows acceptance commands

Use the existing Visual Studio 2022 / MSVC v143 x64 and Qt 6.12 setup. Supply the directory containing `OpenCASCADEConfig.cmake` and the OCCT DLL directory for the matching binary package:

```powershell
cmake --preset windows-msvc2022 `
  -DOpenCASCADE_DIR="C:/path/to/occt/cmake" `
  -DCFDWORKBENCH_OCCT_BIN_DIR="C:/path/to/occt/bin"

cmake --build --preset windows-debug --parallel 4
ctest --preset windows-debug --output-on-failure

cmake --build --preset windows-release --parallel 4
ctest --preset windows-release --output-on-failure
```

CMake must report `OpenCASCADE CAD kernel: enabled`. If it reports that OCCT was not found, the GUI build may still succeed but CAD import is intentionally disabled; that is not a Milestone 2 CAD acceptance pass.

Launch the Debug application:

```powershell
.\build\windows-msvc2022\Debug\CFDWorkbench.exe
```

Acceptance checklist:

1. Import `cad_unit_box.step`; confirm 1 solid body, 6 faces and 12 edges appear.
2. Import `cad_unit_box.iges`; confirm 6 separate surface components rather than one synthetic body.
3. Import `cad_unit_box.brep` and `cad_unit_box.stl`; confirm previews appear.
4. Import `cad_two_solids.brep`; confirm two distinct body nodes and selecting either body highlights only its own faces.
5. Select individual faces and edges from the tree. Also test viewport face click and Shift+left-click edge selection.
6. Repeat edge selection while the viewport is set to Shaded.
7. Generate/import a mesh while the CAD model is loaded; Fit View must include both layers.
8. Save the project, close it, reopen it and confirm the CAD source is restored from the project-relative asset.
9. Confirm importing CAD itself does not launch Gmsh; Gmsh runs only through the explicit Generate Mesh action.
10. Re-run existing WSL/Foundation 14 detection and solver `-help` smoke tests to check no regression to the existing backend.

Record any native compiler errors, Qt runtime errors, DLL load errors or geometry-specific failures before proceeding to Milestone 3.
