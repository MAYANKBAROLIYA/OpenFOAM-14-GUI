CFD WORKBENCH 0.8.0 — SHIPMESHER / SNAPPYHEXMESH BOUNDARY FIX

The detailed change and validation report is:
  SHIPMESHER_NATIVE_POLYMESH_BOUNDARY_FIX_2026-12-07.md

The root cause was that native OpenFOAM boundary patches have names and
polyPatch types, not Gmsh physical tags. The native mesh model used physicalTag
zero correctly, but saved-project deserialization rejected zero. The fix now
preserves and accepts this native no-tag sentinel while mesh-aware validation
continues to enforce positive physical tags for Gmsh sources.

All 72 portable CTest tests passed (71 in one batch and the long runner test
separately). The portable core build completed. This archive has not been
compiled with the user's Windows MSVC/Qt/VTK stack and has not run against the
user's actual OpenFOAM Foundation 14 ShipMesher case.

For Windows validation, use a fresh extraction folder and run:
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-test-windows.ps1 -Parallel 2
