CFD Workbench 0.8.0 — Large Mesh Viewport Performance Patch

Apply the PATCH ZIP to the root of your existing source checkout, preserving folders. Back up your project first.

Then, from the project root in a Visual Studio 2022 x64 developer PowerShell:
  cmake --build .\build\windows-msvc2022 --config Release --parallel 2

Launch the rebuilt app from:
  .\build\windows-msvc2022\Release\CFDWorkbench.exe

New display selector in the central viewport:
  Mesh: Hidden
  Mesh: Outline
  Mesh: Preview (LOD)

Behavior:
- CAD + mesh: CAD remains visible; mesh defaults to Hidden.
- Mesh only: defaults to a bounding-box outline.
- Preview is a display-only sample capped at 12,000 exterior faces. It never replaces the full solver mesh.
- Import/validation work for Gmsh and OpenFOAM polyMesh is moved to background workers.

The patch does not change solver equations, OpenFOAM case dictionaries, mesh topology, or solver input data.

Validation scope:
- Core Release build and 61 selected CTest tests passed in the available environment.
- One release-provenance test fails on the unmodified baseline too.
- Qt GUI was not compiled or run here because this environment does not have the required Windows + MSVC 2022 + Qt 6 desktop toolchain.
- No runtime benchmark with a 7.5-million-cell mesh or OpenFOAM solver run was possible here.
- Read CFDWorkbench_LargeMesh_Performance_Report.md for full details.
