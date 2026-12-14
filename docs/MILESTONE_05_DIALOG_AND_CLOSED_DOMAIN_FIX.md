# M5 follow-up — 3D engineering dialog and closed-domain setup

**Date:** 22 November 2026  
**Base:** Uploaded CFD Workbench 0.8.0 M5 working tree, branch `milestone-5-3d-openfoam-case-generation`, HEAD `5bc8e00`  
**Change policy:** additive, targeted correction; existing M5, CAD, mesh, runtime deployment, solver and project code retained.

## Defects found from the Windows GUI session

1. The 3D Engineering Model Setup dialog requested a fixed 1180×900 size and a 980×760 minimum. Its form was inside a scroll area, but the Save/Cancel footer was below the scroll area. On the user's scaled 1600×900 desktop, the dialog extended below the usable screen and hid the footer. The button existed in source; it was inaccessible due to dialog sizing.
2. `BoundaryConditionConfiguration` defaulted every boundary velocity to `(1,0,0)`, including a patch automatically identified as a no-slip wall. The no-slip writer correctly used `noSlip` and ignored that vector, but the UI showed a misleading 1 m/s wall velocity.
3. Engineering-model validation required at least one velocity inlet and one pressure outlet for every mesh. This made a sealed all-wall enclosure (the user's mesh has one `walls` physical patch) impossible to save, even though a closed-domain laminar case with pressure reference is valid and is suitable for mesh conversion/checkMesh. That prevented M5 case generation before the mesh-check step.

## Changes made

### 1. Screen-aware engineering dialog

- Determine the active/parent screen and use `QScreen::availableGeometry()`.
- Bound the dialog width and height to the usable screen area with a margin.
- Lower the minimum size to a screen-compatible range.
- Keep the existing form inside its `QScrollArea`; keep the existing Save Engineering Model and Cancel action bar outside the scroll area and visible at the bottom.
- Retain the existing validation-before-accept behaviour and configuration serialization path. No alternative save mechanism or persistence format was introduced.

### 2. Boundary defaults

- Boundary configuration records now default to zero velocity.
- The mesh-derived default configuration assigns `(1,0,0)` only to a suggested velocity-inlet patch.
- No-slip wall, symmetry, pressure outlet and other non-inlet patches default to `(0,0,0)`.
- Existing explicitly saved per-patch values continue to be deserialized and validated; no existing project settings are silently rewritten.

### 3. Closed-domain engineering model support

- Laminar configurations containing only wall/symmetry (or other explicitly assigned supported patches) are no longer rejected merely because they have no inlet/outlet pair.
- A flow-through setup that defines only an inlet or only an outlet remains rejected; it must include both.
- RANS initialization still requires a velocity inlet, because the current turbulence initial-field derivation uses inlet speed. A stationary all-wall enclosure must use Laminar in this milestone.
- The dialog note explains closed-domain versus flow-through boundary setup.
- The existing pressure reference cell/value remains validated and written into SIMPLE/PIMPLE controls.

## Regression coverage added

- Inlet defaults remain non-zero; no-slip wall defaults are zero.
- A one-physical-patch `walls` enclosure validates as an engineering model.
- A closed all-wall laminar model validates; one-sided inlet/outlet configurations fail; closed-domain RANS without an inlet fails.
- The 3D case generator creates and structurally validates a closed all-wall Foundation 14 case with `noSlip` velocity conditions and a pressure reference cell.
- The M4 structural test checks screen-aware dialog sizing, a fixed action footer outside the scrolling form, and the closed-domain user guidance.

## Verification

On the available Linux validation host (GCC 14.2; Qt GUI deliberately disabled; OpenCASCADE not available):

- Debug configure and core build: passed.
- Debug CTest: **31/31 passed**.
- Release configure and core build: passed.
- Release CTest: **31/31 passed**.
- `git diff --check`: passed.

Native MSVC/Qt GUI recompilation of the new dialog sizing change was not available in this Linux environment. The user had already verified, on their Windows workstation before this follow-up, a 30/30 Windows CTest run and successful standalone GUI launch with CAD import, Gmsh mesh import (307 points, 966 tetrahedra, 2,190 faces), and OpenFOAM Foundation 14 detection. The modified dialog and closed-domain case path still require a rebuild and GUI run on that workstation.

## Remaining M5 acceptance gate

The user must rebuild this updated source on Windows, open the 3D Engineering Model Setup dialog, verify the visible Save/Cancel footer and zero velocity on the `walls` patch, save the laminar closed-domain model, generate the 3D case, and run the actual MSH 4.1 → ASCII MSH 2.2 → `gmshToFoam` → `checkMesh` sequence through WSL/OpenFOAM Foundation 14.

No real conversion/checkMesh result is claimed by this follow-up. Existing mesh-quality diagnostics (including the previously documented small-determinant warning) must remain visible and must not be suppressed. Do not declare M5 accepted or begin M6 until this final target-machine check is complete.
