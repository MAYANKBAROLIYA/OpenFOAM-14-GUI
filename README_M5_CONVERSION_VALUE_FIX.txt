CFD WORKBENCH — MILESTONE 5 foamDictionary -value FIX
=====================================================

This is a narrow source overlay for the M11 CFD Workbench project. It changes
only the M5 Gmsh-to-OpenFOAM conversion helper, the pre-conversion refresh of
that helper, and targeted regression coverage. It does not modify the CFD
solver or other mesh/physics functionality.

INSTALL
-------
1. Close CFD Workbench.
2. Back up the current project folder.
3. Extract this ZIP into the project ROOT, allowing these files to overwrite
   their matching paths. Do not delete the build directory or generated cases.

BUILD ON THE EXISTING WINDOWS SETUP
-----------------------------------
From PowerShell in the project root:

cmake --build .\build\windows-msvc2022 --config Release --target CFDWorkbench --parallel 2

Run:

.\build\windows-msvc2022\Release\CFDWorkbench.exe

EXISTING M5 CASES
-----------------
Do not regenerate an existing M5 case just to receive this correction. When
Convert Gmsh Mesh is invoked for an M5 case, the application first validates
the case marker and required source/manifest files, then atomically refreshes
only:

system/cfdw-convert-gmsh-to-foam.sh

The GUI output reports that the case-local helper was refreshed before Bash
runs it. The corrected readbacks both use `foamDictionary -value`.

VERIFICATION
------------
The portable Linux Debug build completed (47/47 build steps). The 38-test
regression batch passed, including the M5 shell mock and 3D case generator
contract. This environment did not have the native Windows MSVC/Qt/VTK GUI or
WSL OpenFOAM Foundation 14 runtime, so perform the existing Windows Release
build and a real GUI conversion on the target machine.

See docs/MILESTONE_05_CONVERSION_VALUE_FIX_HANDOFF.md for the change details,
regression coverage, and exact verification scope.
